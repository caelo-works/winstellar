#pragma once

#include <QColor>
#include <QIcon>

class QApplication;

// Colours, stylesheet and icons. The same dark palette as WinStellar, whatever
// the desktop theme: astronomical frames are judged against a dark surround.
namespace nux::theme {

inline constexpr QColor kWindow  {0x0b, 0x0d, 0x10};
inline constexpr QColor kViewport{0x05, 0x07, 0x0a};
inline constexpr QColor kText    {0xe0, 0xe2, 0xe5};
inline constexpr QColor kMuted   {0x8b, 0x93, 0xa0};
inline constexpr QColor kDisabled{0x55, 0x5b, 0x63};
inline constexpr QColor kAccent  {0x7d, 0xd3, 0xfc};
inline constexpr QColor kLine    {0x22, 0x26, 0x2c};
inline constexpr QColor kCaption {0xf0, 0xe8, 0x82};

void apply(QApplication& app);

// Green (good) -> amber -> red (bad), t in [0, 1].
[[nodiscard]] QColor quality_color(float t);

enum class Glyph {
    Open, Export, Previous, Next, Fit, ActualSize, ZoomOut, ZoomIn,
    RotateLeft, RotateRight, Histogram, Inspect, Measurements, Headers, Folder, About,
};
[[nodiscard]] QIcon icon(Glyph g);

}  // namespace nux::theme
