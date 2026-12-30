#include "frame.h"

#include "fits_core/fits_render.h"

#include <algorithm>
#include <memory>

namespace nux {
namespace {

constexpr int kSmallestLevel = 512;   // below this, halving again gains nothing

QImage wrap(fitsx::RenderedBitmap&& rb) {
    if (rb.width <= 0 || rb.height <= 0 || rb.bgra.empty()) return {};
    auto* owner = new fitsx::RenderedBitmap(std::move(rb));
    return QImage(owner->bgra.data(), owner->width, owner->height, owner->stride_bytes,
                  QImage::Format_RGB32,
                  [](void* p) { delete static_cast<fitsx::RenderedBitmap*>(p); }, owner);
}

QImage halve(const QImage& src) {
    const int w = src.width(), h = src.height();
    const int dw = (w + 1) / 2, dh = (h + 1) / 2;
    QImage dst(dw, dh, QImage::Format_RGB32);
    if (dst.isNull()) return {};
    for (int y = 0; y < dh; ++y) {
        const uchar* a = src.constScanLine(2 * y);
        const uchar* b = src.constScanLine(std::min(2 * y + 1, h - 1));
        uchar* d = dst.scanLine(y);
        const int pairs = w / 2;
        for (int x = 0; x < pairs; ++x)
            for (int c = 0; c < 4; ++c)
                d[4 * x + c] = static_cast<uchar>(
                    (a[8 * x + c] + a[8 * x + 4 + c] + b[8 * x + c] + b[8 * x + 4 + c] + 2) / 4);
        if (dw > pairs)
            for (int c = 0; c < 4; ++c)
                d[4 * pairs + c] = static_cast<uchar>((a[8 * pairs + c] + b[8 * pairs + c] + 1) / 2);
    }
    return dst;
}

}  // namespace

int RenderedFrame::level_for(double zoom) const {
    int k = 0;
    while (k + 1 < static_cast<int>(levels.size()) && zoom * (2 << k) <= 1.0) ++k;
    return k;
}

RenderedFrame render_frame(const fitsx::FitsImage& img, const fitsx::StretchParams& stretch) {
    RenderedFrame f;
    QImage full = wrap(fitsx::render_to_bgra(img, stretch));
    if (full.isNull()) return f;
    f.levels.push_back(std::move(full));
    while (std::max(f.levels.back().width(), f.levels.back().height()) > 2 * kSmallestLevel) {
        QImage half = halve(f.levels.back());
        if (half.isNull()) break;
        f.levels.push_back(std::move(half));
    }
    return f;
}

}  // namespace nux
