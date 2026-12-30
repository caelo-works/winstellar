#pragma once

#include "fits_core/fits_image.h"

#include <QImage>

#include <vector>

namespace nux {

// The displayed form of an image: the 8-bit frame, plus halved copies so that a
// large frame shown small is averaged instead of sampled (sampling makes noise
// sparkle and stars flicker while zooming).
struct RenderedFrame {
    std::vector<QImage> levels;   // [0] full size, [k] reduced 2^k times

    [[nodiscard]] bool empty() const { return levels.empty(); }
    [[nodiscard]] const QImage& full() const { return levels.front(); }
    // Smallest copy that still has at least one pixel per screen pixel.
    [[nodiscard]] int level_for(double zoom) const;
};

[[nodiscard]] RenderedFrame render_frame(const fitsx::FitsImage& img,
                                         const fitsx::StretchParams& stretch);

}  // namespace nux
