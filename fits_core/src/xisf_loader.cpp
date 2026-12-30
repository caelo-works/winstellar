#include "fits_core/xisf_loader.h"
#include "fits_core/image_limits.h"

#include <pugixml.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <sstream>
#include <string>

namespace fitsx {

namespace {

constexpr size_t kMagicSize = 8;
constexpr size_t kHeaderPrefixSize = 16;   // magic(8) + xml_len(4) + reserved(4)

PixelType parse_sample_format(const std::string& s) {
    if (s == "UInt8")    return PixelType::UInt8;
    if (s == "UInt16")   return PixelType::UInt16;
    if (s == "UInt32")   return PixelType::UInt32;
    if (s == "Int16")    return PixelType::Int16;
    if (s == "Int32")    return PixelType::Int32;
    if (s == "Float32")  return PixelType::Float32;
    if (s == "Float64")  return PixelType::Float64;
    return PixelType::Unknown;
}

// Parse "attachment:OFFSET:SIZE[:COMPRESSION:UNCOMP_SIZE]"
bool parse_location(const std::string& loc,
                    uint64_t& offset, uint64_t& size,
                    std::string& compression) {
    if (loc.rfind("attachment:", 0) != 0) return false;
    std::string s = loc.substr(11);
    std::vector<std::string> parts;
    size_t p = 0;
    while (p < s.size()) {
        size_t q = s.find(':', p);
        if (q == std::string::npos) { parts.push_back(s.substr(p)); break; }
        parts.push_back(s.substr(p, q - p));
        p = q + 1;
    }
    if (parts.size() < 2) return false;
    try {
        offset = std::stoull(parts[0]);
        size = std::stoull(parts[1]);
    } catch (...) { return false; }
    if (parts.size() >= 3) compression = parts[2];
    return true;
}

// Parse "W:H:C" geometry attribute.
bool parse_geometry(const std::string& g, int& w, int& h, int& c) {
    std::stringstream ss(g);
    char colon1 = 0, colon2 = 0;
    return static_cast<bool>(ss >> w >> colon1 >> h >> colon2 >> c) &&
           colon1 == ':' && colon2 == ':';
}

// FITS keyword values in XISF XML are stored as the FITS-style raw value:
//   string keywords come quoted: <FITSKeyword name="OBJECT" value="'M33'"/>
//   numeric: <FITSKeyword name="EXPTIME" value="100.000"/>
// We trim the surrounding quotes / whitespace so downstream lookups (which
// reuse the FITS path) see a clean value.
std::string trim_xisf_value(const std::string& raw) {
    size_t a = 0, b = raw.size();
    while (a < b && (raw[a] == ' ' || raw[a] == '\t')) ++a;
    while (b > a && (raw[b - 1] == ' ' || raw[b - 1] == '\t')) --b;
    if (b - a >= 2 && raw[a] == '\'' && raw[b - 1] == '\'') {
        ++a; --b;
        while (b > a && raw[b - 1] == ' ') --b;   // FITS strings are space-padded
    }
    return raw.substr(a, b - a);
}

}  // namespace

size_t xisf_sample_bytes(PixelType t) noexcept {
    switch (t) {
        case PixelType::UInt8:   return 1;
        case PixelType::Int16:
        case PixelType::UInt16:  return 2;
        case PixelType::Int32:
        case PixelType::UInt32:
        case PixelType::Float32: return 4;
        case PixelType::Float64: return 8;
        default:                 return 0;
    }
}

bool is_xisf(const void* buffer, size_t size) noexcept {
    if (!buffer || size < kMagicSize) return false;
    return std::memcmp(buffer, "XISF0100", kMagicSize) == 0;
}

XisfParseResult parse_xisf_header(const void* buffer, size_t size) {
    XisfParseResult res;
    if (!is_xisf(buffer, size)) {
        res.error = "Not an XISF file (magic mismatch)";
        return res;
    }
    if (size < kHeaderPrefixSize) {
        res.error = "Buffer too small for XISF header prefix";
        return res;
    }
    const auto* p = static_cast<const uint8_t*>(buffer);
    uint32_t xml_len = 0;
    std::memcpy(&xml_len, p + kMagicSize, 4);
    res.xml_length = xml_len;

    if (size < kHeaderPrefixSize + xml_len) {
        res.error = "Buffer truncated before XML header end";
        return res;
    }

    pugi::xml_document doc;
    pugi::xml_parse_result pr = doc.load_buffer(
        p + kHeaderPrefixSize, xml_len, pugi::parse_default, pugi::encoding_utf8);
    if (!pr) {
        res.error = std::string("XML parse error: ") + pr.description();
        return res;
    }
    pugi::xml_node root = doc.child("xisf");
    if (!root) {
        res.error = "Root <xisf> element missing";
        return res;
    }
    pugi::xml_node img = root.child("Image");
    if (!img) {
        res.error = "<Image> element missing";
        return res;
    }

    auto& h = res.header;
    const std::string geometry = img.attribute("geometry").as_string();
    if (!parse_geometry(geometry, h.width, h.height, h.channels)) {
        res.error = "Bad geometry attribute: " + geometry;
        return res;
    }
    // Reject non-positive / absurd geometry before any pixel-buffer sizing.
    if (!dimensions_ok(h.width, h.height, h.channels)) {
        res.error = "Image dimensions out of range: " + geometry;
        return res;
    }

    h.sample_format = parse_sample_format(img.attribute("sampleFormat").as_string());
    if (h.sample_format == PixelType::Unknown) {
        res.error = "Unsupported sampleFormat";
        return res;
    }
    const std::string color = img.attribute("colorSpace").as_string();
    h.color_rgb = (color == "RGB");

    const std::string loc = img.attribute("location").as_string();
    if (!parse_location(loc, h.pixel_offset, h.pixel_size, h.compression)) {
        res.error = "Bad location attribute: " + loc;
        return res;
    }
    h.compressed = !h.compression.empty();

    // Collect FITSKeyword children. XISF keywords mirror FITS exactly so we
    // can reuse the FitsImage::find_header lookups downstream unchanged.
    for (pugi::xml_node kw = img.child("FITSKeyword"); kw;
         kw = kw.next_sibling("FITSKeyword")) {
        FitsHeader fh;
        fh.key     = kw.attribute("name").as_string();
        fh.value   = trim_xisf_value(kw.attribute("value").as_string());
        fh.comment = kw.attribute("comment").as_string();
        if (!fh.key.empty()) h.fits_keywords.push_back(std::move(fh));
    }

    res.success = true;
    return res;
}

LoadResult load_xisf_from_memory(const void* buffer, size_t size) {
    auto parsed = parse_xisf_header(buffer, size);
    if (!parsed.success) {
        LoadResult out;
        out.error = std::move(parsed.error);
        return out;
    }
    return decode_xisf_pixels(parsed.header, buffer, size);
}

LoadResult decode_xisf_pixels(const XisfHeaderInfo& h, const void* buffer, size_t size) {
    LoadResult out;
    if (h.compressed) {
        out.error = "Compressed XISF (" + h.compression + ") not yet supported";
        return out;
    }
    const size_t bps = xisf_sample_bytes(h.sample_format);
    if (bps == 0) { out.error = "Unsupported sampleFormat"; return out; }

    // Reject non-positive geometry before casting to size_t: a negative int
    // becomes an enormous size_t and would poison every size computation below.
    if (h.width <= 0 || h.height <= 0) {
        out.error = "Non-positive XISF geometry";
        return out;
    }
    const size_t npix = static_cast<size_t>(h.width) *
                        static_cast<size_t>(h.height);

    // RGB XISF stores R, G, B planes contiguously after pixel_offset. Load
    // all three when the file declares RGB; otherwise fall back to the
    // single-plane mono path. Mono / Gray + multi-channel "Gray" XISFs both
    // come out as 1 plane.
    const bool rgb = h.color_rgb && h.channels == 3;
    const size_t planes_to_load = rgb ? 3u : 1u;

    // Overflow-safe bounds check. pixel_offset and the geometry come straight
    // from the file; the naive `pixel_offset + planes*channel_bytes > size` can
    // wrap 64-bit arithmetic (offset near 2^64, or npix*bps overflowing) and let
    // a wild pointer slip past the guard into convert_plane(). Check each
    // multiply with a division, and compare the offset against `size - need`
    // rather than adding.
    if (bps != 0 && npix > SIZE_MAX / bps) {
        out.error = "XISF pixel geometry overflows";
        return out;
    }
    const size_t channel_bytes = npix * bps;
    if (channel_bytes != 0 && planes_to_load > SIZE_MAX / channel_bytes) {
        out.error = "XISF pixel geometry overflows";
        return out;
    }
    const size_t need = planes_to_load * channel_bytes;
    if (h.pixel_offset > size || need > size - h.pixel_offset) {
        out.error = "Buffer truncated before pixel data end (need full file)";
        return out;
    }

    const auto* pix_base = static_cast<const uint8_t*>(buffer) + h.pixel_offset;

    FitsImage img;
    img.width = h.width;
    img.height = h.height;
    img.source_type = h.sample_format;
    img.data.resize(npix);
    if (rgb) {
        img.data_g.resize(npix);
        img.data_b.resize(npix);
    }

    // Pointer table indexed by plane order: 0=R(data), 1=G(data_g), 2=B(data_b).
    float* plane_ptr[3] = { img.data.data(),
                            rgb ? img.data_g.data() : nullptr,
                            rgb ? img.data_b.data() : nullptr };

    // Convert one source plane (sample-format-dispatch) into a destination
    // float buffer, sanitizing NaN/Inf on the float input paths. Integer
    // formats are finite by construction so the sanitize branch is skipped.
    auto convert_plane = [&](const uint8_t* src, float* dst) -> bool {
        switch (h.sample_format) {
            case PixelType::Float32: {
                std::memcpy(dst, src, npix * sizeof(float));
                for (size_t i = 0; i < npix; ++i) {
                    if (!std::isfinite(dst[i])) dst[i] = 0.0f;
                }
                return true;
            }
            case PixelType::Float64: {
                const double* s = reinterpret_cast<const double*>(src);
                for (size_t i = 0; i < npix; ++i) {
                    float v = static_cast<float>(s[i]);
                    if (!std::isfinite(v)) v = 0.0f;
                    dst[i] = v;
                }
                return true;
            }
            case PixelType::UInt8: {
                for (size_t i = 0; i < npix; ++i)
                    dst[i] = static_cast<float>(src[i]);
                return true;
            }
            case PixelType::UInt16: {
                const uint16_t* s = reinterpret_cast<const uint16_t*>(src);
                for (size_t i = 0; i < npix; ++i)
                    dst[i] = static_cast<float>(s[i]);
                return true;
            }
            case PixelType::Int16: {
                const int16_t* s = reinterpret_cast<const int16_t*>(src);
                for (size_t i = 0; i < npix; ++i)
                    dst[i] = static_cast<float>(s[i]);
                return true;
            }
            case PixelType::UInt32: {
                const uint32_t* s = reinterpret_cast<const uint32_t*>(src);
                for (size_t i = 0; i < npix; ++i)
                    dst[i] = static_cast<float>(s[i]);
                return true;
            }
            case PixelType::Int32: {
                const int32_t* s = reinterpret_cast<const int32_t*>(src);
                for (size_t i = 0; i < npix; ++i)
                    dst[i] = static_cast<float>(s[i]);
                return true;
            }
            default:
                return false;
        }
    };

    for (size_t p = 0; p < planes_to_load; ++p) {
        if (!convert_plane(pix_base + p * channel_bytes, plane_ptr[p])) {
            out.error = "Unsupported sample format";
            return out;
        }
    }

    // Global min/max across all loaded planes -- gives a balanced stretch
    // across R, G, B without per-channel auto-white-balance (left for v2).
    float vmin = std::numeric_limits<float>::infinity();
    float vmax = -std::numeric_limits<float>::infinity();
    for (size_t p = 0; p < planes_to_load; ++p) {
        const float* dst = plane_ptr[p];
        for (size_t i = 0; i < npix; ++i) {
            const float v = dst[i];
            if (v < vmin) vmin = v;
            if (v > vmax) vmax = v;
        }
    }
    if (!std::isfinite(vmin) || vmax <= vmin) { vmin = 0.0f; vmax = 1.0f; }
    img.source_min = vmin;
    img.source_max = vmax;
    img.headers = h.fits_keywords;

    out.image = std::move(img);
    out.success = true;
    return out;
}

}  // namespace fitsx
