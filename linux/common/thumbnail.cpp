#include "thumbnail.h"

#include "fits_core/preview.h"

#include <exception>

namespace nuxstellar {

fitsx::RenderedBitmap render_thumbnail(const std::filesystem::path& path, int max_size,
                                       std::string* error) noexcept {
    try {
        const auto preview = fitsx::load_preview(path, max_size);
        if (!preview.success) {
            if (error) *error = preview.error;
            return {};
        }
        return fitsx::render_to_bgra(preview.image, preview.stretch, max_size, max_size);
    } catch (const std::exception& e) {
        // Header-driven allocations can throw on a hostile or corrupt file.
        if (error) *error = e.what();
        return {};
    }
}

}  // namespace nuxstellar
