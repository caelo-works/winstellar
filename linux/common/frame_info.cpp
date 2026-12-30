#include "frame_info.h"

#include "fits_core/cache.h"
#include "fits_core/fits_headers.h"
#include "fits_core/fits_loader.h"
#include "fits_core/raw_loader.h"
#include "fits_core/xisf_loader.h"

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstring>
#include <ctime>
#include <initializer_list>

namespace nux {
namespace {

constexpr size_t kFirstRead = 64 * 1024;             // what the cache key covers
constexpr size_t kMaxHeaderRead = 32 * 1024 * 1024;
constexpr size_t kRawHeaderRead = 4 * 1024 * 1024;

constexpr FieldSpec kFields[] = {
#define NUX_FIELD(id, key, title, decimals, numeric, shown) {key, title, decimals, numeric != 0, shown != 0},
#include "frame_fields.inc"
#undef NUX_FIELD
};
static_assert(std::size(kFields) == kFieldCount);

FieldValue& at(FieldValues& v, Field f) { return v[static_cast<size_t>(f)]; }

double rounded(double v, int decimals) {
    const double s = std::pow(10.0, decimals);
    return std::round(v * s) / s;
}

// The start of a regular file, read further on request.
class Head {
public:
    explicit Head(const std::filesystem::path& path) {
        // Not blocking: opening a named pipe would otherwise wait for a writer.
        fd_ = ::open(path.c_str(), O_RDONLY | O_CLOEXEC | O_NONBLOCK);
        struct stat st {};
        if (fd_ < 0 || ::fstat(fd_, &st) != 0 || !S_ISREG(st.st_mode)) return;
        file_size_ = static_cast<size_t>(st.st_size);
        read_up_to(kFirstRead);
    }
    ~Head() { if (fd_ >= 0) ::close(fd_); }
    Head(const Head&) = delete;
    Head& operator=(const Head&) = delete;

    void read_up_to(size_t size) {
        size = std::min(size, file_size_);
        size_t have = bytes_.size();
        if (size <= have) return;
        bytes_.resize(size);
        while (have < size) {
            const ssize_t n = ::pread(fd_, bytes_.data() + have, size - have, static_cast<off_t>(have));
            if (n < 0 && errno == EINTR) continue;
            if (n <= 0) break;
            have += static_cast<size_t>(n);
        }
        bytes_.resize(have);
    }
    const char* data() const { return bytes_.data(); }
    size_t size() const { return bytes_.size(); }
    size_t file_size() const { return file_size_; }

private:
    int fd_ = -1;
    size_t file_size_ = 0;
    std::string bytes_;
};

// Headers and size of the picture, from the cache or the start of the file.
bool read_headers(Head& head, const std::string& key, fitsx::CachedMetadata& out) {
    auto& cache = fitsx::AnalysisCache::instance();
    if (auto known = cache.lookup_metadata(key)) {
        out = std::move(*known);
        return true;
    }
    bool ok = false;
    switch (fitsx::detect_format(head.data(), head.size())) {
        case fitsx::ImageFormat::Xisf: {
            auto r = fitsx::parse_xisf_header(head.data(), head.size());
            if (!r.success) {
                head.read_up_to(kMaxHeaderRead);
                r = fitsx::parse_xisf_header(head.data(), head.size());
            }
            ok = r.success;
            out = {r.header.width, r.header.height, std::move(r.header.fits_keywords)};
            break;
        }
        case fitsx::ImageFormat::Raw: {
            head.read_up_to(kRawHeaderRead);
            auto r = fitsx::parse_raw_metadata(head.data(), head.size());
            ok = r.success;
            out = {r.width, r.height, std::move(r.headers)};
            break;
        }
        case fitsx::ImageFormat::Fits: {
            // The headers nearly always fit in the first read; over a network,
            // asking for more at once would cost a hundred times as much.
            for (size_t upto : {kFirstRead, size_t{1024 * 1024}, kMaxHeaderRead}) {
                const size_t before = head.size();
                head.read_up_to(upto);
                if (upto != kFirstRead && head.size() == before) break;
                auto r = fitsx::parse_fits_metadata(head.data(), head.size());
                if (!r.success) continue;
                ok = true;
                out = {r.width, r.height, std::move(r.headers)};
                break;
            }
            break;
        }
    }
    if (ok) cache.store_metadata(key, out);
    return ok;
}

// 16 zero-width characters whose byte order is the numbers' order.
std::string sort_key(double v) {
    float f = static_cast<float>(v);
    if (f == 0.0f) f = 0.0f;   // -0 and 0 are the same number
    uint32_t bits = 0;
    std::memcpy(&bits, &f, sizeof(bits));
    // Order of the bit patterns: negatives reversed, below the positives.
    bits = bits & 0x80000000u ? ~bits : bits | 0x80000000u;
    static const char* const kDigits[] = {"\u200B", "\u200C", "\u200D", "\u2060"};
    std::string key;
    for (int shift = 30; shift >= 0; shift -= 2) key += kDigits[(bits >> shift) & 3u];
    return key;
}

std::string number_text(double v, int decimals) {
    char b[400];   // the largest double in full, plus decimals
    const auto r = decimals >= 0
                       ? std::to_chars(b, b + sizeof(b), v, std::chars_format::fixed, decimals)
                       : std::to_chars(b, b + sizeof(b), v, std::chars_format::general, 6);
    if (r.ec != std::errc{}) return {};
    std::string s(b, r.ptr);
    // "-0.0" once rounded
    if (s.size() > 1 && s[0] == '-' && s.find_first_not_of("-0.") == std::string::npos) s.erase(0, 1);
    return s;
}

}  // namespace

const FieldSpec& field_spec(Field f) { return kFields[static_cast<size_t>(f)]; }

void set_measurements(FieldValues& v, const fitsx::AnalysisResult& r) {
    for (Field f : kMeasured) at(v, f) = {};
    if (!r.success) return;
    const auto number = [&](Field f, double x) {
        if (std::isfinite(x)) at(v, f) = rounded(x, field_spec(f).decimals);
    };
    at(v, Field::Stars) = int64_t{r.star_count};
    if (r.star_count > 0) {
        number(Field::Hfr, r.hfr_median);
        number(Field::HfrSd, r.hfr_stddev);
        number(Field::Fwhm, r.fwhm_median);
        number(Field::Eccentricity, r.eccentricity_median);
    }
    number(Field::PixelMean, r.mean);
    number(Field::PixelSd, r.stddev);
    number(Field::PixelMedian, r.median);
    number(Field::PixelMad, r.mad);
    if (std::isfinite(r.min_value)) at(v, Field::PixelMin) = r.min_value;
    if (std::isfinite(r.max_value)) at(v, Field::PixelMax) = r.max_value;
}

FrameInfo read_frame_info(const std::filesystem::path& path) {
    FrameInfo info;
    Head head(path);
    if (head.size() == 0) return info;
    {
        // The key covers the first 64 KB (zero-filled if shorter) and the size.
        std::string sample(head.data(), std::min(head.size(), kFirstRead));
        sample.resize(kFirstRead, '\0');
        info.cache_key = fitsx::compute_cache_key(sample.data(), head.file_size());
    }

    fitsx::CachedMetadata meta;
    if (!read_headers(head, info.cache_key, meta)) return info;
    info.readable = true;

    fitsx::FitsImage img;   // only for its header lookups
    img.headers = std::move(meta.headers);
    FieldValues& v = info.fields;

    const auto text = [&](Field f, const char* key) {
        std::string s;
        if (img.find_header(key, s) && !s.empty()) at(v, f) = std::move(s);
    };
    const auto real = [&](Field f, std::initializer_list<const char*> keys) {
        double d = 0;
        for (const char* key : keys)
            if (img.find_header_double(key, d) && std::isfinite(d)) {
                at(v, f) = rounded(d, field_spec(f).decimals);
                return;
            }
    };
    const auto integer = [&](Field f, std::initializer_list<const char*> keys) {
        long n = 0;
        for (const char* key : keys)
            if (img.find_header_int(key, n)) {
                at(v, f) = int64_t{n};
                return;
            }
    };
    text(Field::Object, "OBJECT");
    text(Field::Filter, "FILTER");
    text(Field::Telescope, "TELESCOP");
    text(Field::Instrument, "INSTRUME");
    text(Field::ImageType, "IMAGETYP");
    text(Field::BayerPattern, "BAYERPAT");
    text(Field::Software, "SWCREATE");
    real(Field::Exposure, {"EXPTIME", "EXPOSURE"});
    real(Field::SensorTemp, {"CCD-TEMP", "CCDTEMP"});
    real(Field::FocalLength, {"FOCALLEN"});
    real(Field::FocalRatio, {"FOCRATIO"});
    integer(Field::Gain, {"GAIN"});
    integer(Field::Offset, {"OFFSET"});
    integer(Field::FocuserPosition, {"FOCPOS", "FOCUSPOS"});

    std::string date;
    if (img.find_header("DATE-OBS", date))
        if (const auto ticks = fitsx::parse_dateobs_to_filetime(date)) {
            constexpr int64_t kTo1970 = 11644473600000LL;   // from 1601, in ms
            at(v, Field::DateObs) = UtcTime{*ticks / 10000 - kTo1970};
        }
    if (meta.width > 0 && meta.height > 0) at(v, Field::Dimensions) = PixelSize{meta.width, meta.height};

    if (const auto known = fitsx::AnalysisCache::instance().lookup(info.cache_key)) {
        info.measured = true;
        set_measurements(v, *known);
    }
    return info;
}

fitsx::AnalysisResult measure_frame(const std::filesystem::path& path) {
    const std::string key = fitsx::compute_cache_key_from_file(path);
    auto& cache = fitsx::AnalysisCache::instance();
    if (!key.empty())
        if (auto known = cache.lookup(key)) return *known;
    const auto loaded = fitsx::load_from_file(path);
    if (!loaded.success) return {};
    const auto r = fitsx::run_analysis(loaded.image);
    if (!key.empty() && r.success) cache.store(key, r);
    return r;
}

std::string sortable_text(Field f, const FieldValue& v) {
    if (const auto* n = std::get_if<int64_t>(&v))
        return sort_key(static_cast<double>(*n)) + std::to_string(*n);
    if (const auto* d = std::get_if<double>(&v))
        return sort_key(*d) + number_text(*d, field_spec(f).decimals);
    if (const auto* s = std::get_if<PixelSize>(&v))
        return sort_key(static_cast<double>(s->width) * s->height) +
               std::to_string(s->width) + " × " + std::to_string(s->height);
    if (const auto* t = std::get_if<UtcTime>(&v)) {
        const auto seconds = std::chrono::floor<std::chrono::seconds>(std::chrono::milliseconds(t->ms_since_1970));
        const std::time_t when = seconds.count();
        std::tm utc{};
        char b[64];
        if (!::gmtime_r(&when, &utc) || std::strftime(b, sizeof(b), "%Y-%m-%d %H:%M:%S", &utc) == 0) return {};
        return b;
    }
    if (const auto* s = std::get_if<std::string>(&v)) {
        std::string out = *s;
        for (char& c : out)
            if (static_cast<unsigned char>(c) < 0x20 || c == 0x7f) c = ' ';
        return out;
    }
    return {};
}

}  // namespace nux
