#pragma once

#include "fits_core/fits_render.h"

#include <filesystem>
#include <string>

namespace nuxstellar {

// Decode `path`, apply the automatic stretch and shrink it to fit a
// max_size x max_size square. Smaller images are not enlarged.
//
// Never throws: a corrupt file yields an empty bitmap (width 0) and, when
// `error` is given, the reason.
[[nodiscard]] fitsx::RenderedBitmap render_thumbnail(const std::filesystem::path& path,
                                                     int max_size,
                                                     std::string* error = nullptr) noexcept;

}  // namespace nuxstellar
