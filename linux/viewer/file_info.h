#pragma once

#include "frame_info.h"

#include <QString>
#include <QStringList>
#include <QVariant>

#include <array>
#include <string>

// What the folder table knows about a file without decoding its picture.
namespace nux {

// The file's own columns around the frame's fields, in the same order as Field.
enum class Column {
    Name,
#define NUX_FIELD(id, key, title, decimals, numeric, shown) id,
#include "frame_fields.inc"
#undef NUX_FIELD
    FileSize, Modified,
    Count_,
};
inline constexpr int kColumnCount = static_cast<int>(Column::Count_);

struct ColumnSpec {
    const char* title;     // English source text
    int decimals;          // see frame_fields.inc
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
