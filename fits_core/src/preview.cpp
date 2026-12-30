// A preview needs a small fraction of a large frame, but reading all of it is
// what costs: file managers decode several files at once and give up after a
// couple of seconds, which a folder of 100 MB masters on a network share exceeds.
//
// So only thin bands of rows are read, and each becomes one row of a reduced
// frame. That frame is re-wrapped as a small file of the same format and handed
// to the regular decoder, which keeps scaling and colour handling in one place.

#include "fits_core/preview.h"

#include "fits_core/fits_loader.h"
#include "fits_core/image_limits.h"
#include "fits_core/xisf_loader.h"

#include "platform.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace fitsx {

namespace {

// Files below this are quick to read whole, which averages every pixel. File
// size, not image size: an XISF can hold weight maps several times the image.
constexpr uint64_t kSparseThresholdBytes = 32u << 20;
// Samples kept per preview pixel, per axis, for the renderer to average.
// A multiple of the largest cell (see PixelBlock).
constexpr size_t kOversample = 2;
// One row in this many is read, in bands.
constexpr size_t kBandShare = 4;

constexpr size_t kFitsBlock = 2880;
constexpr size_t kFitsCard = 80;
constexpr size_t kMaxHeaderBytes = 16u << 20;

struct FileCloser {
    void operator()(std::FILE* f) const noexcept { std::fclose(f); }
};
using File = std::unique_ptr<std::FILE, FileCloser>;

// Uncompressed planar pixels inside a file.
struct PixelBlock {
    uint64_t offset = 0;
    size_t width = 0, height = 0, planes = 1;
    PixelType type = PixelType::Unknown;
    size_t sample_bytes = 0;
    bool big_endian = false;    // FITS is, XISF is not
    size_t cell = 1;            // 2 for a Bayer mosaic: 2x2 tiles must stay whole

    uint64_t bytes() const { return uint64_t{width} * height * planes * sample_bytes; }
};

// Start of block `i` out of `n` blocks of `size` spread evenly over `total`,
// from one edge to the other.
size_t spread(size_t i, size_t n, size_t size, size_t total) {
    return n < 2 ? 0 : i * (total - size) / (n - 1);
}

// The reduced frame, twice: `mean` averages everything read and is what gets
// drawn; `spot` keeps single pixels. Averaging removes noise, and the auto
// stretch is driven by noise, so the stretch is computed on `spot` to look the
// same as it would on the full frame.
struct Reduced {
    size_t width = 0, height = 0;
    std::vector<float> mean, spot;
};

// Size of the reduced frame, in cells, and how many cells each one averages.
struct Plan {
    size_t cells_x = 0, cells_y = 0;
    size_t step = 0;            // below 2, a sparse read is pointless
};

// The reduced frame is an exact multiple of the picture render_to_bgra will
// draw, so both paths give a preview of the same size.
Plan make_plan(const PixelBlock& b, int max_side) {
    const double scale = static_cast<double>(max_side) / static_cast<double>(std::max(b.width, b.height));
    auto drawn = [&](size_t n) {
        return static_cast<size_t>(std::max(1L, std::lround(static_cast<double>(n) * scale)));
    };
    const size_t per_pixel = kOversample / b.cell;
    Plan p;
    p.cells_x = drawn(b.width) * per_pixel;
    p.cells_y = drawn(b.height) * per_pixel;
    p.step = std::min(b.width / b.cell / p.cells_x, b.height / b.cell / p.cells_y);
    return p;
}

template <typename T>
T load_sample(const uint8_t* p, bool swap) {
    uint8_t raw[sizeof(T)];
    std::memcpy(raw, p, sizeof(T));
    if (swap) std::reverse(raw, raw + sizeof(T));
    T v;
    std::memcpy(&v, raw, sizeof(T));
    return v;
}

template <typename T>
void to_floats(const uint8_t* src, size_t n, bool swap, float* dst) {
    for (size_t i = 0; i < n; ++i) {
        const float v = static_cast<float>(load_sample<T>(src + i * sizeof(T), swap));
        dst[i] = std::isfinite(v) ? v : 0.0f;   // as the full decoders do
    }
}

bool to_floats(const PixelBlock& b, const uint8_t* src, size_t n, float* dst) {
    // Every platform this ships on is little endian.
    switch (b.type) {
        case PixelType::UInt8:   to_floats<uint8_t>(src, n, false, dst); return true;
        case PixelType::Int16:   to_floats<int16_t>(src, n, b.big_endian, dst); return true;
        case PixelType::UInt16:  to_floats<uint16_t>(src, n, b.big_endian, dst); return true;
        case PixelType::Int32:   to_floats<int32_t>(src, n, b.big_endian, dst); return true;
        case PixelType::UInt32:  to_floats<uint32_t>(src, n, b.big_endian, dst); return true;
        case PixelType::Float32: to_floats<float>(src, n, b.big_endian, dst); return true;
        case PixelType::Float64: to_floats<double>(src, n, b.big_endian, dst); return true;
        default:                 return false;
    }
}

std::optional<Reduced> read_reduced(std::FILE* f, const PixelBlock& b, const Plan& plan) {
    const size_t full_x = b.width / b.cell, full_y = b.height / b.cell;   // in cells
    const size_t cells_x = plan.cells_x, cells_y = plan.cells_y, step = plan.step;
    const size_t band = std::max<size_t>(1, step / kBandShare);   // cells read out of `step`

    Reduced out;
    out.width = cells_x * b.cell;
    out.height = cells_y * b.cell;
    out.mean.resize(out.width * out.height * b.planes);
    out.spot.resize(out.mean.size());

    const size_t row_bytes = b.width * b.sample_bytes;
    const size_t band_rows = band * b.cell;
    auto band_offset = [&](size_t plane, size_t cy) {
        return b.offset + (uint64_t{plane} * b.height + spread(cy, cells_y, step, full_y) * b.cell) * row_bytes;
    };
    // Announce every band first: on a network share this turns hundreds of
    // successive round trips into a few overlapping ones.
    for (size_t p = 0; p < b.planes; ++p)
        for (size_t cy = 0; cy < cells_y; ++cy)
            platform::prefetch(f, band_offset(p, cy), row_bytes * band_rows);

    std::vector<uint8_t> raw(row_bytes * band_rows);
    std::vector<float> px(b.width * band_rows);
    const float scale = 1.0f / static_cast<float>(band * step);
    for (size_t p = 0; p < b.planes; ++p) {
        for (size_t cy = 0; cy < cells_y; ++cy) {
            if (!platform::seek_to(f, band_offset(p, cy)) ||
                std::fread(raw.data(), 1, raw.size(), f) != raw.size() ||
                !to_floats(b, raw.data(), px.size(), px.data()))
                return std::nullopt;
            for (size_t r = 0; r < b.cell; ++r) {
                const size_t to = ((p * cells_y + cy) * b.cell + r) * out.width;
                for (size_t x = 0; x < out.width; ++x) {
                    // Same position inside the tile, over every tile of the block.
                    const size_t first = spread(x / b.cell, cells_x, step, full_x) * b.cell + x % b.cell;
                    float sum = 0.0f;
                    for (size_t j = 0; j < band; ++j) {
                        const float* row = px.data() + (j * b.cell + r) * b.width + first;
                        for (size_t i = 0; i < step; ++i) sum += row[i * b.cell];
                    }
                    out.mean[to + x] = sum * scale;
                    out.spot[to + x] = px[r * b.width + first];
                }
            }
        }
    }
    return out;
}

// Decode both versions with `decode` and pair the averaged image with the
// stretch of the other one.
template <typename Decode>
std::optional<Preview> finish(const Reduced& r, Decode&& decode) {
    LoadResult mean = decode(r.mean), spot = decode(r.spot);
    if (!mean.success || !spot.success) return std::nullopt;
    Preview out;
    out.success = true;
    out.stretch = compute_auto_stretch(spot.image);
    out.image = std::move(mean.image);
    // Stretch parameters are fractions of this range, so it goes with them.
    out.image.source_min = spot.image.source_min;
    out.image.source_max = spot.image.source_max;
    return out;
}

// ------------------------------------------------------------------- XISF ---

std::optional<Preview> preview_xisf(std::FILE* f, uint64_t file_size, int max_side) {
    uint8_t prefix[16];
    if (std::fread(prefix, 1, sizeof prefix, f) != sizeof prefix) return std::nullopt;
    uint32_t xml_bytes = 0;
    std::memcpy(&xml_bytes, prefix + 8, 4);
    if (xml_bytes > kMaxHeaderBytes || xml_bytes > file_size - sizeof prefix) return std::nullopt;

    std::vector<uint8_t> head(sizeof prefix + xml_bytes);
    std::memcpy(head.data(), prefix, sizeof prefix);
    if (std::fread(head.data() + sizeof prefix, 1, xml_bytes, f) != xml_bytes) return std::nullopt;

    auto parsed = parse_xisf_header(head.data(), head.size());
    XisfHeaderInfo& h = parsed.header;
    if (!parsed.success || h.compressed) return std::nullopt;

    PixelBlock b;
    b.offset = h.pixel_offset;
    b.width = static_cast<size_t>(h.width);
    b.height = static_cast<size_t>(h.height);
    b.planes = (h.color_rgb && h.channels == 3) ? 3 : 1;
    b.type = h.sample_format;
    b.sample_bytes = xisf_sample_bytes(h.sample_format);
    if (b.sample_bytes == 0 || b.offset > file_size || b.bytes() > file_size - b.offset)
        return std::nullopt;

    const Plan plan = make_plan(b, max_side);
    if (plan.step < 2) return std::nullopt;
    const auto reduced = read_reduced(f, b, plan);
    if (!reduced) return std::nullopt;

    h.width = static_cast<int>(reduced->width);
    h.height = static_cast<int>(reduced->height);
    h.sample_format = PixelType::Float32;
    h.pixel_offset = 0;
    h.pixel_size = reduced->mean.size() * sizeof(float);
    return finish(*reduced, [&](const std::vector<float>& px) {
        return decode_xisf_pixels(h, px.data(), px.size() * sizeof(float));
    });
}

// ------------------------------------------------------------------- FITS ---

// Integer value of a mandatory (fixed-format) header card.
bool card_int(const std::vector<char>& head, const char* key, long& out) {
    const std::string want = (std::string(key) + "        ").substr(0, 8) + "= ";
    for (size_t p = 0; p + kFitsCard <= head.size(); p += kFitsCard) {
        if (std::memcmp(head.data() + p, want.data(), want.size()) != 0) continue;
        const std::string value(head.data() + p + 10, 20);
        char* end = nullptr;
        out = std::strtol(value.c_str(), &end, 10);
        return end != value.c_str();
    }
    return false;
}

bool has_card(const std::vector<char>& head, const char* key8) {
    for (size_t p = 0; p + kFitsCard <= head.size(); p += kFitsCard)
        if (std::memcmp(head.data() + p, key8, 8) == 0) return true;
    return false;
}

void set_card_int(std::vector<char>& head, const char* key, long value) {
    const std::string want = (std::string(key) + "        ").substr(0, 8) + "= ";
    for (size_t p = 0; p + kFitsCard <= head.size(); p += kFitsCard) {
        if (std::memcmp(head.data() + p, want.data(), want.size()) != 0) continue;
        std::string digits = std::to_string(value);
        digits.insert(0, 20 - digits.size(), ' ');
        std::memcpy(head.data() + p + 10, digits.data(), 20);
        return;
    }
}

// The whole primary header, padded to a block. Empty if it never ends.
std::vector<char> read_fits_header(std::FILE* f) {
    std::vector<char> head;
    while (head.size() < kMaxHeaderBytes) {
        const size_t at = head.size();
        head.resize(at + kFitsBlock);
        if (std::fread(head.data() + at, 1, kFitsBlock, f) != kFitsBlock) return {};
        for (size_t p = at; p < head.size(); p += kFitsCard)
            if (std::memcmp(head.data() + p, "END     ", 8) == 0) return head;
    }
    return {};
}

// Only a plain image in the primary HDU; anything else (extensions, tile
// compression, cubes) returns nullopt and takes the regular path.
std::optional<Preview> preview_fits(std::FILE* f, uint64_t file_size, int max_side) {
    std::vector<char> head = read_fits_header(f);
    long bitpix = 0, naxis = 0, w = 0, h = 0, planes = 1;
    if (head.empty() || !card_int(head, "BITPIX", bitpix) || !card_int(head, "NAXIS", naxis) ||
        naxis < 2 || naxis > 3 || !card_int(head, "NAXIS1", w) || !card_int(head, "NAXIS2", h) ||
        (naxis == 3 && !card_int(head, "NAXIS3", planes)) || (planes != 1 && planes != 3) ||
        !dimensions_ok(w, h))
        return std::nullopt;
    PixelType type = PixelType::Unknown;
    switch (bitpix) {
        case 8:   type = PixelType::UInt8; break;
        case 16:  type = PixelType::Int16; break;    // unsigned data is Int16 + BZERO
        case 32:  type = PixelType::Int32; break;
        case -32: type = PixelType::Float32; break;
        case -64: type = PixelType::Float64; break;
        default:  return std::nullopt;
    }

    PixelBlock b;
    b.offset = head.size();
    b.width = static_cast<size_t>(w);
    b.height = static_cast<size_t>(h);
    b.planes = static_cast<size_t>(planes);
    b.type = type;
    b.sample_bytes = static_cast<size_t>(std::labs(bitpix)) / 8;
    b.big_endian = true;
    b.cell = (planes == 1 && has_card(head, "BAYERPAT")) ? 2 : 1;
    if (b.offset > file_size || b.bytes() > file_size - b.offset) return std::nullopt;

    const Plan plan = make_plan(b, max_side);
    if (plan.step < 2) return std::nullopt;
    const auto reduced = read_reduced(f, b, plan);
    if (!reduced) return std::nullopt;

    // BZERO and BSCALE stay in the header and apply to the averages just as well.
    set_card_int(head, "BITPIX", -32);
    set_card_int(head, "NAXIS1", static_cast<long>(reduced->width));
    set_card_int(head, "NAXIS2", static_cast<long>(reduced->height));
    return finish(*reduced, [&](const std::vector<float>& px) {
        std::vector<uint8_t> file(head.begin(), head.end());
        const size_t at = file.size();
        file.resize((at + px.size() * sizeof(float) + kFitsBlock - 1) / kFitsBlock * kFitsBlock);
        for (size_t i = 0; i < px.size(); ++i) {
            uint8_t* to = file.data() + at + i * sizeof(float);
            std::memcpy(to, &px[i], sizeof(float));
            std::reverse(to, to + sizeof(float));
        }
        return load_from_memory(file.data(), file.size());
    });
}

std::optional<Preview> preview_sparse(const std::filesystem::path& path, int max_side) {
    const File f{platform::open_read(path)};
    if (!f || max_side <= 0) return std::nullopt;
    const long long size = platform::file_size(f.get());
    if (size <= static_cast<long long>(kSparseThresholdBytes)) return std::nullopt;
    platform::expect_scattered_reads(f.get());
    // Every read below is a whole band; buffering would split each into three.
    std::setvbuf(f.get(), nullptr, _IONBF, 0);

    char magic[8] = {};
    if (std::fread(magic, 1, sizeof magic, f.get()) != sizeof magic ||
        !platform::seek_to(f.get(), 0))
        return std::nullopt;
    if (is_xisf(magic, sizeof magic))
        return preview_xisf(f.get(), static_cast<uint64_t>(size), max_side);
    if (std::memcmp(magic, "SIMPLE  ", sizeof magic) == 0)
        return preview_fits(f.get(), static_cast<uint64_t>(size), max_side);
    return std::nullopt;
}

}  // namespace

Preview load_preview(const std::filesystem::path& path, int max_side) {
    if (auto sparse = preview_sparse(path, max_side)) return std::move(*sparse);

    LoadResult full = load_from_file(path, /*prefer_fast=*/true);
    Preview out;
    out.success = full.success;
    out.error = std::move(full.error);
    if (full.success) {
        out.stretch = compute_auto_stretch(full.image);
        out.image = std::move(full.image);
    }
    return out;
}

}  // namespace fitsx
