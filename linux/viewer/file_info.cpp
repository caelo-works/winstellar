#include "file_info.h"

#include "fits_core/cache.h"
#include "fits_core/fits_headers.h"
#include "fits_core/fits_loader.h"
#include "fits_core/raw_loader.h"
#include "fits_core/xisf_loader.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QSize>
#include <QTimeZone>

#include <algorithm>
#include <cmath>
#include <filesystem>

namespace nux {
namespace {

constexpr qint64 kFirstRead = 64 * 1024;             // what the cache key covers
constexpr qint64 kMaxHeaderRead = 32 * 1024 * 1024;
constexpr qint64 kRawHeaderRead = 4 * 1024 * 1024;

constexpr ColumnSpec kColumns[] = {
    {QT_TRANSLATE_NOOP("nux::Columns", "Name"), -1, false, true},
    {QT_TRANSLATE_NOOP("nux::Columns", "Stars"), 0, true, true},
    {QT_TRANSLATE_NOOP("nux::Columns", "HFR (px)"), 2, true, true},
    {QT_TRANSLATE_NOOP("nux::Columns", "HFR SD"), 2, true, false},
    {QT_TRANSLATE_NOOP("nux::Columns", "FWHM (px)"), 2, true, true},
    {QT_TRANSLATE_NOOP("nux::Columns", "Eccentricity"), 2, true, true},
    {QT_TRANSLATE_NOOP("nux::Columns", "Object"), -1, false, true},
    {QT_TRANSLATE_NOOP("nux::Columns", "Filter"), -1, false, true},
    {QT_TRANSLATE_NOOP("nux::Columns", "Exposure (s)"), 2, true, true},
    {QT_TRANSLATE_NOOP("nux::Columns", "Date observed (UTC)"), -1, false, true},
    {QT_TRANSLATE_NOOP("nux::Columns", "Gain"), 0, true, true},
    {QT_TRANSLATE_NOOP("nux::Columns", "Offset"), 0, true, false},
    {QT_TRANSLATE_NOOP("nux::Columns", "Sensor temp (°C)"), 1, true, true},
    {QT_TRANSLATE_NOOP("nux::Columns", "Telescope"), -1, false, false},
    {QT_TRANSLATE_NOOP("nux::Columns", "Instrument"), -1, false, false},
    {QT_TRANSLATE_NOOP("nux::Columns", "Focal length (mm)"), 0, true, false},
    {QT_TRANSLATE_NOOP("nux::Columns", "Focal ratio (f/)"), 1, true, false},
    {QT_TRANSLATE_NOOP("nux::Columns", "Focuser position"), 0, true, false},
    {QT_TRANSLATE_NOOP("nux::Columns", "Image type"), -1, false, false},
    {QT_TRANSLATE_NOOP("nux::Columns", "Bayer pattern"), -1, false, false},
    {QT_TRANSLATE_NOOP("nux::Columns", "Software"), -1, false, false},
    {QT_TRANSLATE_NOOP("nux::Columns", "Pixel mean"), 0, true, false},
    {QT_TRANSLATE_NOOP("nux::Columns", "Pixel SD"), 0, true, false},
    {QT_TRANSLATE_NOOP("nux::Columns", "Pixel median"), 0, true, true},
    {QT_TRANSLATE_NOOP("nux::Columns", "Pixel MAD"), 0, true, false},
    {QT_TRANSLATE_NOOP("nux::Columns", "Min"), -1, true, false},
    {QT_TRANSLATE_NOOP("nux::Columns", "Max"), -1, true, false},
    {QT_TRANSLATE_NOOP("nux::Columns", "Dimensions"), -1, true, false},
    {QT_TRANSLATE_NOOP("nux::Columns", "Size"), -1, true, true},
    {QT_TRANSLATE_NOOP("nux::Columns", "Modified"), -1, false, false},
};
static_assert(std::size(kColumns) == static_cast<size_t>(kColumnCount));

QVariant& at(ColumnValues& v, Column c) { return v[static_cast<size_t>(c)]; }

double rounded(double v, int decimals) {
    const double s = std::pow(10.0, decimals);
    return std::round(v * s) / s;
}

// Headers and size of the picture, from the cache or the start of the file.
bool read_headers(QFile& f, QByteArray head, const std::string& key, fitsx::CachedMetadata& out) {
    auto& cache = fitsx::AnalysisCache::instance();
    if (auto known = cache.lookup_metadata(key)) {
        out = std::move(*known);
        return true;
    }
    const auto read_up_to = [&](qint64 size) {
        size = std::min(size, f.size());
        if (size > head.size()) head += f.read(size - head.size());
    };
    const auto size = [&] { return static_cast<size_t>(head.size()); };

    bool ok = false;
    switch (fitsx::detect_format(head.constData(), size())) {
        case fitsx::ImageFormat::Xisf: {
            auto r = fitsx::parse_xisf_header(head.constData(), size());
            if (!r.success) {
                read_up_to(kMaxHeaderRead);
                r = fitsx::parse_xisf_header(head.constData(), size());
            }
            ok = r.success;
            out = {r.header.width, r.header.height, std::move(r.header.fits_keywords)};
            break;
        }
        case fitsx::ImageFormat::Raw: {
            read_up_to(kRawHeaderRead);
            auto r = fitsx::parse_raw_metadata(head.constData(), size());
            ok = r.success;
            out = {r.width, r.height, std::move(r.headers)};
            break;
        }
        case fitsx::ImageFormat::Fits: {
            // The headers nearly always fit in the first read; over a network,
            // asking for more at once would cost a hundred times as much.
            for (qint64 upto : {kFirstRead, qint64{1024 * 1024}, kMaxHeaderRead}) {
                const qint64 before = head.size();
                read_up_to(upto);
                if (upto != kFirstRead && head.size() == before) break;
                auto r = fitsx::parse_fits_metadata(head.constData(), size());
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

}  // namespace

const ColumnSpec& column_spec(Column c) { return kColumns[static_cast<size_t>(c)]; }

void set_measurements(ColumnValues& v, const fitsx::AnalysisResult& r) {
    for (Column c : {Column::Stars, Column::Hfr, Column::HfrSd, Column::Fwhm, Column::Eccentricity,
                     Column::PixelMean, Column::PixelSd, Column::PixelMedian, Column::PixelMad,
                     Column::PixelMin, Column::PixelMax})
        at(v, c) = {};
    if (!r.success) return;
    const auto number = [&](Column c, double x) {
        if (std::isfinite(x)) at(v, c) = rounded(x, std::max(0, column_spec(c).decimals));
    };
    at(v, Column::Stars) = r.star_count;
    if (r.star_count > 0) {
        number(Column::Hfr, r.hfr_median);
        number(Column::HfrSd, r.hfr_stddev);
        number(Column::Fwhm, r.fwhm_median);
        number(Column::Eccentricity, r.eccentricity_median);
    }
    number(Column::PixelMean, r.mean);
    number(Column::PixelSd, r.stddev);
    number(Column::PixelMedian, r.median);
    number(Column::PixelMad, r.mad);
    if (std::isfinite(r.min_value)) at(v, Column::PixelMin) = r.min_value;
    if (std::isfinite(r.max_value)) at(v, Column::PixelMax) = r.max_value;
}

FileInfo read_file_info(const QString& path) {
    FileInfo info;
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Unbuffered)) return info;
    QByteArray head = f.read(kFirstRead);
    if (head.isEmpty()) return info;
    {
        // The key covers the first 64 KB (zero-filled if shorter) and the size.
        QByteArray sample = head;
        sample.resize(kFirstRead, '\0');
        info.cache_key = fitsx::compute_cache_key(sample.constData(), static_cast<size_t>(f.size()));
    }

    fitsx::CachedMetadata meta;
    if (!read_headers(f, std::move(head), info.cache_key, meta)) return info;
    info.readable = true;

    fitsx::FitsImage img;   // only for its header lookups
    img.headers = std::move(meta.headers);
    ColumnValues& v = info.values;

    const auto text = [&](Column c, const char* key) {
        std::string s;
        if (img.find_header(key, s) && !s.empty()) at(v, c) = QString::fromUtf8(s);
    };
    const auto real = [&](Column c, std::initializer_list<const char*> keys) {
        double d = 0;
        for (const char* key : keys)
            if (img.find_header_double(key, d) && std::isfinite(d)) {
                at(v, c) = rounded(d, column_spec(c).decimals);
                return;
            }
    };
    const auto integer = [&](Column c, std::initializer_list<const char*> keys) {
        long n = 0;
        for (const char* key : keys)
            if (img.find_header_int(key, n)) {
                at(v, c) = static_cast<qlonglong>(n);
                return;
            }
    };
    text(Column::Object, "OBJECT");
    text(Column::Filter, "FILTER");
    text(Column::Telescope, "TELESCOP");
    text(Column::Instrument, "INSTRUME");
    text(Column::ImageType, "IMAGETYP");
    text(Column::BayerPattern, "BAYERPAT");
    text(Column::Software, "SWCREATE");
    real(Column::Exposure, {"EXPTIME", "EXPOSURE"});
    real(Column::SensorTemp, {"CCD-TEMP", "CCDTEMP"});
    real(Column::FocalLength, {"FOCALLEN"});
    real(Column::FocalRatio, {"FOCRATIO"});
    integer(Column::Gain, {"GAIN"});
    integer(Column::Offset, {"OFFSET"});
    integer(Column::FocuserPosition, {"FOCPOS", "FOCUSPOS"});

    std::string date;
    if (img.find_header("DATE-OBS", date))
        if (const auto ticks = fitsx::parse_dateobs_to_filetime(date)) {
            constexpr qint64 kTo1970 = 11644473600000LL;   // from 1601, in ms
            at(v, Column::DateObs) =
                QDateTime::fromMSecsSinceEpoch(*ticks / 10000 - kTo1970, QTimeZone::UTC);
        }
    if (meta.width > 0 && meta.height > 0) at(v, Column::Dimensions) = QSize(meta.width, meta.height);

    if (const auto known = fitsx::AnalysisCache::instance().lookup(info.cache_key)) {
        info.measured = true;
        set_measurements(v, *known);
    }
    return info;
}

fitsx::AnalysisResult measure_file(const QString& path) {
    const std::filesystem::path p = QFile::encodeName(path).toStdString();
    const std::string key = fitsx::compute_cache_key_from_file(p);
    auto& cache = fitsx::AnalysisCache::instance();
    if (!key.empty())
        if (auto known = cache.lookup(key)) return *known;
    const auto loaded = fitsx::load_from_file(p);
    if (!loaded.success) return {};
    const auto r = fitsx::run_analysis(loaded.image);
    if (!key.empty() && r.success) cache.store(key, r);
    return r;
}

QStringList image_name_filters() {
    static const char* const kSuffixes[] = {
        "fit",  "fits", "fts", "fit.fz", "fits.fz", "fts.fz", "xisf",
        "nef",  "nrw",  "cr2", "cr3",    "arw",     "sr2",    "dng",
        "pef",  "srw",  "iiq", "raf",    "orf",     "rw2"};
    QStringList out;
    for (const char* s : kSuffixes) out << QStringLiteral("*.") + QLatin1String(s);
    return out;
}

QString open_dialog_filters() {
    // Most desktops match these patterns with regard to case, and cameras
    // write upper-case names.
    const auto patterns = [](const QStringList& lower) {
        QStringList all = lower;
        for (const QString& s : lower) all << s.toUpper();
        return all.join(QLatin1Char(' '));
    };
    const QStringList all = image_name_filters();
    const auto tr = [](const char* s) { return QCoreApplication::translate("nux::OpenDialog", s); };
    return QStringList{tr("Astro images") + QStringLiteral(" (%1)").arg(patterns(all)),
                       tr("FITS") + QStringLiteral(" (%1)").arg(patterns(all.mid(0, 6))),
                       tr("XISF") + QStringLiteral(" (%1)").arg(patterns(all.mid(6, 1))),
                       tr("Camera RAW") + QStringLiteral(" (%1)").arg(patterns(all.mid(7))),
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
