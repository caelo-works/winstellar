#include "exporter.h"

#include "fits_core/export_pixels.h"
#include "fits_core/fits_render.h"
#include "fits_core/fits_writer.h"
#include "fits_version.h"
#include "tiff_writer.h"

#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QImageWriter>
#include <QSaveFile>

#include <algorithm>
#include <filesystem>

namespace nux {
namespace {

QString text(const char* s) { return QCoreApplication::translate("nux::Exporter", s); }

std::filesystem::path to_path(const QString& s) { return QFile::encodeName(s).toStdString(); }

QString product() { return QStringLiteral("NuxStellar " FITS_VERSION_STR); }

// What someone opening the file needs to turn its numbers back into the
// source's. English and with a decimal point whatever the user's language.
QByteArray linear_description(const fitsx::Linear16Scale& s, int rotation) {
    const QString range = s.identity
        ? QStringLiteral("Pixel values are the source data verbatim (integers, unrescaled).")
        : QStringLiteral("DN 0..65535 maps linearly to source range [%1, %2]; value = lo + DN*(hi-lo)/65535.")
              .arg(QString::number(s.lo, 'g', 9), QString::number(s.hi, 'g', 9));
    return QStringLiteral("%1 linear export. Unstretched. %2 Rotation: %3 deg CW.")
        .arg(product(), range, QString::number(rotation)).toUtf8();
}

ExportOutcome export_fits(const ExportRequest& req, const std::function<bool()>& is_cancelled) {
    fitsx::FitsExportOptions opt;
    opt.display_rotation_deg = req.rotation;
    opt.source_path = to_path(req.source);
    opt.expect_width = req.image->width;
    opt.expect_height = req.image->height;
    opt.app_version = FITS_VERSION_STR;
    for (QChar c : QFileInfo(req.source).fileName())   // FITS headers are ASCII
        opt.source_name += c.unicode() >= 32 && c.unicode() < 127 ? static_cast<char>(c.unicode()) : '?';
    opt.mode = req.source.isEmpty()    ? fitsx::FitsExportMode::FromImageOnly
             : req.allow_memory_fits   ? fitsx::FitsExportMode::Auto
                                       : fitsx::FitsExportMode::FromSourceOnly;
    const auto r = fitsx::write_fits_export(to_path(req.destination), *req.image, opt, is_cancelled);
    ExportOutcome out;
    out.success = r.success;
    out.cancelled = r.cancelled;
    if (!r.success && !r.cancelled)
        out.error = r.error.empty() ? text("The FITS file could not be written.") : QString::fromUtf8(r.error);
    return out;
}

bool write_tiff(QSaveFile& file, const ExportRequest& req, const std::function<bool()>& is_cancelled,
                QString& error) {
    const fitsx::FitsImage& img = *req.image;
    const auto map = fitsx::make_rot_map(img.width, img.height, req.rotation);
    const auto scale = fitsx::compute_linear16_scale(img);
    TiffImage t;
    t.width = map.out_w;
    t.height = map.out_h;
    t.channels = img.is_rgb() ? 3 : 1;
    t.software = product().toUtf8();
    t.description = linear_description(scale, map.deg);
    t.fill = [&](int y, int rows, std::uint16_t* out) {
        if (img.is_rgb()) fitsx::pack_rgb48_rows(img, map, scale, y, rows, out);
        else fitsx::pack_gray16_rows(img, map, scale, y, rows, out);
    };
    return write_tiff16(file, t, is_cancelled, error);
}

bool write_displayed(QSaveFile& file, const ExportRequest& req, const std::function<bool()>& is_cancelled,
                     QString& error) {
    const fitsx::FitsImage& img = *req.image;
    const auto map = fitsx::make_rot_map(img.width, img.height, req.rotation);
    if (req.format == ExportFormat::Jpeg && std::max(map.out_w, map.out_h) > 65535) {
        error = text("The image is too large for a JPEG file (65535 pixels at most). Use PNG or TIFF.");
        return false;
    }
    QImage frame(map.out_w, map.out_h, QImage::Format_BGR888);
    {
        const fitsx::RenderedBitmap rb = fitsx::render_to_bgra(img, req.stretch);
        if (frame.isNull() || rb.width != img.width || rb.height != img.height) {
            error = text("The image could not be rendered for export.");
            return false;
        }
        for (int y = 0; y < map.out_h; ++y) fitsx::pack_bgr24_rows(rb, map, y, 1, frame.scanLine(y));
    }
    if (is_cancelled && is_cancelled()) return false;

    std::string object;
    (void)img.find_header("OBJECT", object);
    QString description = QStringLiteral("exported by ") + product();
    if (!object.empty()) description.prepend(QString::fromUtf8(object) + QStringLiteral(" — "));

    QImageWriter w(&file, req.format == ExportFormat::Jpeg ? "jpeg" : "png");
    if (req.format == ExportFormat::Jpeg) w.setQuality(std::clamp(req.jpeg_quality, 1, 100));
    w.setText(QStringLiteral("Software"), product());
    w.setText(QStringLiteral("Description"), description);
    if (!w.write(frame)) {
        error = file.error() != QFileDevice::NoError
            ? text("Writing the image data failed. The disk may be full.")
            : text("The image could not be encoded: %1.").arg(w.errorString());
        return false;
    }
    return true;
}

}  // namespace

ExportOutcome run_export(const ExportRequest& req, const std::function<bool()>& is_cancelled) {
    ExportOutcome out;
    if (!req.image || req.image->empty()) {
        out.error = text("No image is loaded.");
        return out;
    }
    if (req.destination.isEmpty()) {
        out.error = text("No destination was chosen.");
        return out;
    }
    if (req.format == ExportFormat::Fits) return export_fits(req, is_cancelled);

    QSaveFile file(req.destination);
    if (!file.open(QIODevice::WriteOnly)) {
        out.error = text("The destination file could not be created: %1.").arg(file.errorString());
        return out;
    }
    const bool written = req.format == ExportFormat::Tiff ? write_tiff(file, req, is_cancelled, out.error)
                                                          : write_displayed(file, req, is_cancelled, out.error);
    if (!written) {
        file.cancelWriting();
        out.cancelled = out.error.isEmpty();
        return out;
    }
    if (!file.commit()) {
        out.error = text("The file could not be finalised: %1.").arg(file.errorString());
        return out;
    }
    out.success = true;
    return out;
}

QString default_suffix(ExportFormat f) {
    switch (f) {
        case ExportFormat::Jpeg: return QStringLiteral("jpg");
        case ExportFormat::Png:  return QStringLiteral("png");
        case ExportFormat::Tiff: return QStringLiteral("tif");
        case ExportFormat::Fits: return QStringLiteral("fits");
    }
    return {};
}

QString format_label(ExportFormat f) {
    switch (f) {
        case ExportFormat::Jpeg: return text("JPEG — as displayed (stretched)");
        case ExportFormat::Png:  return text("PNG — as displayed (stretched)");
        case ExportFormat::Tiff: return text("TIFF — linear 16-bit (unstretched)");
        case ExportFormat::Fits: return text("FITS — original data (unstretched)");
    }
    return {};
}

std::optional<ExportFormat> format_from_name(const QString& name) {
    const QString n = name.toLower();
    if (n == QLatin1String("jpg") || n == QLatin1String("jpeg")) return ExportFormat::Jpeg;
    if (n == QLatin1String("png")) return ExportFormat::Png;
    if (n == QLatin1String("tif") || n == QLatin1String("tiff")) return ExportFormat::Tiff;
    if (n == QLatin1String("fit") || n == QLatin1String("fits")) return ExportFormat::Fits;
    return std::nullopt;
}

QString fits_source_problem(const QString& source, const fitsx::FitsImage& img, int rotation) {
    using S = fitsx::FitsSourceStatus;
    switch (fitsx::probe_fits_source(to_path(source), img.width, img.height, rotation)) {
        case S::Usable: return {};
        case S::NotFits:
            return text("This image did not come from a FITS file, so there is no original FITS to copy.");
        case S::Missing:
            return text("The original file has been moved, renamed or deleted since it was opened.");
        case S::Changed:
            return text("The original file on disk no longer matches the image on screen.");
        case S::CompressedOrCube:
            return text("The original file is compressed or has an unsupported structure.");
        case S::UnrotatableCfa:
            return text("The colour filter pattern of the original cannot be rotated safely.");
        case S::UnrotatableRowOrder:
            return text("The original declares a row order this rotation cannot preserve.");
        case S::NoPath:
        case S::Unreadable: break;
    }
    return text("The original file cannot be read again.");
}

}  // namespace nux
