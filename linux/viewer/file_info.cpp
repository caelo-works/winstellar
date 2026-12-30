#include "file_info.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QSize>
#include <QTimeZone>

#include <algorithm>
#include <variant>

namespace nux {
namespace {

constexpr ColumnSpec kColumns[] = {
    {"Name", -1, false, true},
#define NUX_FIELD(id, key, title, decimals, numeric, shown) {title, decimals, numeric != 0, shown != 0},
#include "frame_fields.inc"
#undef NUX_FIELD
    {"Size", -1, true, true},
    {"Modified", -1, false, false},
};
static_assert(std::size(kColumns) == static_cast<size_t>(kColumnCount));

struct ToVariant {
    QVariant operator()(std::monostate) const { return {}; }
    QVariant operator()(int64_t n) const { return static_cast<qlonglong>(n); }
    QVariant operator()(double d) const { return d; }
    QVariant operator()(const std::string& s) const { return QString::fromUtf8(s); }
    QVariant operator()(UtcTime t) const { return QDateTime::fromMSecsSinceEpoch(t.ms_since_1970, QTimeZone::UTC); }
    QVariant operator()(PixelSize s) const { return QSize(s.width, s.height); }
};

constexpr size_t kFirstField = static_cast<size_t>(Column::Name) + 1;
static_assert(static_cast<size_t>(Column::FileSize) == kFirstField + kFieldCount);

struct Suffix { char group; const char* text; };
constexpr Suffix kSuffixes[] = {
#define NUX_SUFFIX(group, suffix) {#group[0], suffix},
#include "image_suffixes.inc"
#undef NUX_SUFFIX
};

QStringList patterns_of(char group) {   // 0 for all
    QStringList out;
    for (const Suffix& s : kSuffixes)
        if (!group || s.group == group) out << QStringLiteral("*.") + QLatin1String(s.text);
    return out;
}

}  // namespace

const ColumnSpec& column_spec(Column c) { return kColumns[static_cast<size_t>(c)]; }

void set_measurements(ColumnValues& v, const fitsx::AnalysisResult& r) {
    FieldValues fields;
    set_measurements(fields, r);
    for (Field f : kMeasured)
        v[kFirstField + static_cast<size_t>(f)] = std::visit(ToVariant{}, fields[static_cast<size_t>(f)]);
}

FileInfo read_file_info(const QString& path) {
    FrameInfo frame = read_frame_info(QFile::encodeName(path).toStdString());
    FileInfo info;
    info.readable = frame.readable;
    info.cache_key = std::move(frame.cache_key);
    info.measured = frame.measured;
    for (size_t i = 0; i < kFieldCount; ++i)
        info.values[kFirstField + i] = std::visit(ToVariant{}, frame.fields[i]);
    return info;
}

fitsx::AnalysisResult measure_file(const QString& path) {
    return measure_frame(QFile::encodeName(path).toStdString());
}

QStringList image_name_filters() { return patterns_of(0); }

QString open_dialog_filters() {
    // Most desktops match these patterns with regard to case, and cameras
    // write upper-case names.
    const auto patterns = [](const QStringList& lower) {
        QStringList all = lower;
        for (const QString& s : lower) all << s.toUpper();
        return all.join(QLatin1Char(' '));
    };
    const auto tr = [](const char* s) { return QCoreApplication::translate("nux::OpenDialog", s); };
    return QStringList{tr("Astro images") + QStringLiteral(" (%1)").arg(patterns(patterns_of(0))),
                       tr("FITS") + QStringLiteral(" (%1)").arg(patterns(patterns_of('F'))),
                       tr("XISF") + QStringLiteral(" (%1)").arg(patterns(patterns_of('X'))),
                       tr("Camera RAW") + QStringLiteral(" (%1)").arg(patterns(patterns_of('R'))),
                       tr("All files") + QStringLiteral(" (*)")}
        .join(QStringLiteral(";;"));
}

QStringList list_images(const QString& folder) {
    const QDir dir(folder);
    QStringList names = dir.entryList(image_name_filters(), QDir::Files, QDir::NoSort);   // ignores case
    std::sort(names.begin(), names.end(), natural_less);
    for (QString& n : names) n = dir.absoluteFilePath(n);
    return names;
}

bool natural_less(const QString& a, const QString& b) {
    qsizetype i = 0, j = 0;
    const auto digit = [](QChar c) { return c >= u'0' && c <= u'9'; };
    while (i < a.size() && j < b.size()) {
        if (digit(a[i]) && digit(b[j])) {
            while (i < a.size() && a[i] == u'0') ++i;
            while (j < b.size() && b[j] == u'0') ++j;
            qsizetype ie = i, je = j;
            while (ie < a.size() && digit(a[ie])) ++ie;
            while (je < b.size() && digit(b[je])) ++je;
            if (ie - i != je - j) return ie - i < je - j;   // more digits: larger
            for (; i < ie; ++i, ++j)
                if (a[i] != b[j]) return a[i] < b[j];
            continue;
        }
        const QChar x = a[i].toCaseFolded(), y = b[j].toCaseFolded();
        if (x != y) return x < y;
        ++i;
        ++j;
    }
    if ((a.size() - i) != (b.size() - j)) return a.size() - i < b.size() - j;
    return a < b;   // equal but for case or leading zeros: still a fixed order
}

}  // namespace nux
