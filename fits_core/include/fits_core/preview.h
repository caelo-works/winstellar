#pragma once

#include "fits_image.h"
#include "fits_stretch.h"

#include <filesystem>
#include <string>

namespace fitsx {

// A file reduced to what a preview needs, ready for render_to_bgra.
struct Preview {
    bool success = false;
    std::string error;
    FitsImage image;          // may be smaller than the frame, always >= max_side
    StretchParams stretch;
};

// Load a preview whose longest side is max_side.
//
// Large uncompressed FITS and XISF frames are read sparsely: thin bands of rows
// spread over the image, everything read being averaged. That is several times
// faster than reading the file, above all over a network. Other files are
// decoded by load_from_file with prefer_fast.
[[nodiscard]] Preview load_preview(const std::filesystem::path& path, int max_side);

}  // namespace fitsx
