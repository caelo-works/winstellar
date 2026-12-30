#pragma once

#include "fits_core/analysis.h"

#include <array>
#include <cstdint>
#include <filesystem>
#include <string>
#include <variant>

// What can be told about a frame without decoding its picture.
namespace nux {

enum class Field {
#define NUX_FIELD(id, key, title, decimals, numeric, shown) id,
#include "frame_fields.inc"
#undef NUX_FIELD
    Count_,
};
inline constexpr size_t kFieldCount = static_cast<size_t>(Field::Count_);

struct FieldSpec {
    const char* key;
    const char* title;
    int decimals;
    bool numeric;
    bool shown;
};
[[nodiscard]] const FieldSpec& field_spec(Field f);

struct UtcTime { int64_t ms_since_1970 = 0; };
struct PixelSize { int width = 0, height = 0; };

// Numbers are already rounded to the digits shown.
using FieldValue = std::variant<std::monostate, int64_t, double, std::string, UtcTime, PixelSize>;
using FieldValues = std::array<FieldValue, kFieldCount>;

struct FrameInfo {
    bool readable = false;
    std::string cache_key;     // identifies the content in the analysis cache
    bool measured = false;
    FieldValues fields;
};

// Header fields, plus the measurements if the cache already has them. Reads
// only the start of the file.
[[nodiscard]] FrameInfo read_frame_info(const std::filesystem::path& path);

// The fields measured on the picture, as opposed to read from its headers.
inline constexpr Field kMeasured[] = {
    Field::Stars, Field::Hfr, Field::HfrSd, Field::Fwhm, Field::Eccentricity,
    Field::PixelMean, Field::PixelSd, Field::PixelMedian, Field::PixelMad,
    Field::PixelMin, Field::PixelMax};
void set_measurements(FieldValues& fields, const fitsx::AnalysisResult& r);

// Measure one file, through the cache. Decodes the whole picture.
[[nodiscard]] fitsx::AnalysisResult measure_frame(const std::filesystem::path& path);

// ---- For file managers, which sort every column as text ----

// The value as shown, led by an invisible key that puts numbers in order under
// strcmp(). Never holds a control character. Empty for an empty field.
[[nodiscard]] std::string sortable_text(Field f, const FieldValue& v);

}  // namespace nux
