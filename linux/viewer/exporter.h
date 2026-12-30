#pragma once

#include "fits_core/fits_image.h"

#include <QString>

#include <functional>
#include <memory>
#include <optional>

namespace nux {

// Image export, without any window, so that the export thread and the
// --export command line run the same code.
//
//   JPEG / PNG  what is on screen: stretched, 8 bits per channel
//   TIFF / FITS the linear data, unstretched, at full precision
//
// The rotation applies to all four.
enum class ExportFormat { Jpeg, Png, Tiff, Fits };

struct ExportRequest {
    ExportFormat format = ExportFormat::Jpeg;
    QString destination;
    QString source;                                   // the file the image came from
    std::shared_ptr<const fitsx::FitsImage> image;
    fitsx::StretchParams stretch;                     // JPEG / PNG only
    int rotation = 0;
    int jpeg_quality = 95;
    // The original file cannot be read again and the user accepted a FITS built
    // from the (debayered) image in memory.
    bool allow_memory_fits = false;
};

struct ExportOutcome {
    bool success = false;
    bool cancelled = false;
    QString error;   // a whole sentence, empty on success
};

// Never leaves a partial file: the data goes to a temporary file next to the
// destination, renamed into place at the end.
[[nodiscard]] ExportOutcome run_export(const ExportRequest& req, const std::function<bool()>& is_cancelled = {});

[[nodiscard]] QString default_suffix(ExportFormat f);
[[nodiscard]] QString format_label(ExportFormat f);
[[nodiscard]] std::optional<ExportFormat> format_from_name(const QString& name);

// Why a FITS export cannot start from the original file. Empty when it can.
[[nodiscard]] QString fits_source_problem(const QString& source, const fitsx::FitsImage& img, int rotation);

}  // namespace nux
