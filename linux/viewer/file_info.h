#pragma once

#include "fits_core/analysis.h"

#include <QString>
#include <QStringList>
#include <QVariant>

#include <array>
#include <string>

// What the folder table knows about a file without decoding its picture.
namespace nux {

// Same columns, names and rounding as WinStellar's Explorer columns, with the
// ones used to sort a night's frames first.
enum class Column {
    Name, Stars, Hfr, HfrSd, Fwhm, Eccentricity,
    Object, Filter, Exposure, DateObs, Gain, Offset, SensorTemp,
    Telescope, Instrument, FocalLength, FocalRatio, FocuserPosition,
    ImageType, BayerPattern, Software,
    PixelMean, PixelSd, PixelMedian, PixelMad, PixelMin, PixelMax,
    Dimensions, FileSize, Modified,
    Count_,
};
inline constexpr int kColumnCount = static_cast<int>(Column::Count_);

struct ColumnSpec {
    const char* title;     // English source text
    int decimals;          // numbers: digits shown; -1 = text or integer
    bool numeric;          // right-aligned
    bool shown;            // by default
};
[[nodiscard]] const ColumnSpec& column_spec(Column c);

// Sortable values; an invalid QVariant is an empty cell.
using ColumnValues = std::array<QVariant, static_cast<size_t>(kColumnCount)>;

struct FileInfo {
    bool readable = false;
    std::string cache_key;     // identifies the content in the analysis cache
    bool measured = false;
    ColumnValues values;
};

// Header columns, plus the measurements if the cache already has them. Reads
// only the start of the file.
[[nodiscard]] FileInfo read_file_info(const QString& path);

void set_measurements(ColumnValues& values, const fitsx::AnalysisResult& r);

// Measure one file, through the cache. Decodes the whole picture.
[[nodiscard]] fitsx::AnalysisResult measure_file(const QString& path);

// ---- Folder listing ----

[[nodiscard]] QStringList image_name_filters();        // "*.fits", ...
[[nodiscard]] QString open_dialog_filters();
[[nodiscard]] QStringList list_images(const QString& folder);   // full paths, natural order

// "light_9" before "light_10", ignoring case.
[[nodiscard]] bool natural_less(const QString& a, const QString& b);

}  // namespace nux
