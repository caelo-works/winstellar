#pragma once

#include <QByteArray>
#include <QString>

#include <cstdint>
#include <functional>

class QIODevice;

namespace nux {

struct TiffImage {
    int width = 0, height = 0;
    int channels = 1;            // 1 = grey, 3 = RGB interleaved
    QByteArray software, description;
    // Produce rows [y, y + count) as native-endian 16-bit samples. Called from
    // several threads at once.
    std::function<void(int y, int count, std::uint16_t* out)> fill;
};

// Write a 16-bit TIFF, deflate-compressed with a horizontal predictor.
//
// Qt's own TIFF plugin is optional on most distributions and cannot store
// three 16-bit channels without an alpha one; this needs only zlib.
[[nodiscard]] bool write_tiff16(QIODevice& out, const TiffImage& img,
                                const std::function<bool()>& is_cancelled, QString& error);

}  // namespace nux
