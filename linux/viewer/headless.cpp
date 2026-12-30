#include "headless.h"

#include "exporter.h"
#include "fits_core/analysis.h"
#include "fits_core/fits_loader.h"
#include "fits_core/fits_stretch.h"
#include "fits_version.h"

#include <QFile>
#include <QFileInfo>
#include <QTextStream>

#include <filesystem>

namespace nux {
namespace {

QTextStream& err() {
    static QTextStream s(stderr);
    return s;
}

fitsx::LoadResult load(const QString& path) {
    return fitsx::load_from_file(std::filesystem::path(QFile::encodeName(path).toStdString()));
}

int check(const QStringList& args) {
    if (args.size() < 3) {
        err() << "--check requires a file path\n";
        return 1;
    }
    const auto loaded = load(args[2]);
    if (!loaded.success) {
        err() << "load failed: " << QString::fromUtf8(loaded.error) << '\n';
        return 1;
    }
    const auto r = fitsx::run_analysis(loaded.image);
    QTextStream(stdout) << QStringLiteral("OK %1x%2 headers=%3 min=%4 max=%5 stars=%6 hfr=%7\n")
                               .arg(loaded.image.width).arg(loaded.image.height).arg(loaded.image.headers.size())
                               .arg(QString::number(loaded.image.source_min, 'f', 3),
                                    QString::number(loaded.image.source_max, 'f', 3),
                                    QString::number(r.star_count), QString::number(r.hfr_median, 'f', 2));
    return 0;
}

int export_file(const QStringList& args) {
    if (args.size() < 5) {
        err() << "--export requires <format> <input> <output>\n";
        return 1;
    }
    ExportRequest req;
    if (const auto f = format_from_name(args[2])) {
        req.format = *f;
    } else {
        err() << "unknown export format: " << args[2] << '\n';
        return 1;
    }
    req.source = QFileInfo(args[3]).absoluteFilePath();
    req.destination = QFileInfo(args[4]).absoluteFilePath();
    req.allow_memory_fits = true;
    bool stretch = true;
    for (qsizetype i = 5; i + 1 < args.size(); i += 2) {
        bool ok = true;
        if (args[i] == QLatin1String("--rot")) {
            req.rotation = args[i + 1].toInt(&ok);
            ok = ok && req.rotation % 90 == 0;
        } else if (args[i] == QLatin1String("--quality")) {
            req.jpeg_quality = args[i + 1].toInt(&ok);
        } else if (args[i] == QLatin1String("--stretch")) {
            stretch = args[i + 1] != QLatin1String("none");
        } else {
            ok = false;
        }
        if (!ok) {
            err() << "bad option: " << args[i] << ' ' << args[i + 1] << '\n';
            return 1;
        }
    }

    auto loaded = load(req.source);
    if (!loaded.success) {
        err() << "load failed: " << QString::fromUtf8(loaded.error) << '\n';
        return 1;
    }
    req.image = std::make_shared<const fitsx::FitsImage>(std::move(loaded.image));
    if (req.format == ExportFormat::Fits)
        if (const QString why = fits_source_problem(req.source, *req.image, req.rotation); !why.isEmpty())
            err() << "note: " << why << " Writing the processed image instead.\n";
    if (stretch) req.stretch = fitsx::compute_auto_stretch(*req.image);
    const ExportOutcome out = run_export(req);
    if (!out.success) err() << "export failed: " << out.error << '\n';
    return out.success ? 0 : 1;
}

}  // namespace

int run_headless(const QStringList& args) {
    if (args.size() < 2) return -1;
    try {
        if (args[1] == QLatin1String("--check")) return check(args);
        if (args[1] == QLatin1String("--export")) return export_file(args);
        if (args[1] == QLatin1String("--version")) {
            QTextStream(stdout) << "NuxStellar " << FITS_VERSION_FULL_STR << '\n';
            return 0;
        }
    } catch (const std::exception& e) {
        err() << "failed: " << e.what() << '\n';
        return 1;
    }
    return -1;
}

}  // namespace nux
