#include "background_window.h"

#include "InspectRotation.h"
#include "fits_core/stats.h"
#include "theme.h"

#include <QPainter>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace nux {
namespace {

// Magma-like colour map, t in [0, 1].
QRgb magma(float t) {
    static constexpr float kStops[8][3] = {{0, 0, 4},     {40, 11, 84},  {101, 21, 110}, {159, 42, 99},
                                           {212, 72, 66}, {245, 125, 21}, {250, 193, 39}, {252, 255, 164}};
    t = std::clamp(t, 0.0f, 1.0f) * 7.0f;
    const int i = std::min(6, static_cast<int>(t));
    const float f = t - static_cast<float>(i);
    const auto mix = [&](int c) { return static_cast<int>(kStops[i][c] * (1 - f) + kStops[i + 1][c] * f); };
    return qRgb(mix(0), mix(1), mix(2));
}

}  // namespace

BackgroundWindow::BackgroundWindow(QWidget* parent)
    : ToolWindow(tr("Background map"), QStringLiteral("Background"), {520, 400}, parent) {
    setMinimumSize(300, 220);
}

void BackgroundWindow::set_map(const fitsx::BackgroundMap& m) {
    map_ = m;
    busy_ = false;
    rebuild();
}

void BackgroundWindow::set_busy() {
    clear();
    busy_ = true;
}

void BackgroundWindow::clear() { set_map({}); }

void BackgroundWindow::set_rotation(int degrees) {
    if (degrees == rotation_) return;
    rotation_ = degrees;
    rebuild();
}

void BackgroundWindow::rebuild() {
    heat_ = {};
    update();
    const int rows = map_.rows, cols = map_.cols;
    if (!map_.success || rows <= 0 || cols <= 0 ||
        map_.surface.size() != static_cast<size_t>(rows) * static_cast<size_t>(cols))
        return;
    std::vector<float> values(map_.surface.begin(), map_.surface.end());
    const float lo = fitsx::quantile_inplace(values, 0.02);
    const float span = std::max(fitsx::quantile_inplace(values, 0.98) - lo, 1e-9f);

    std::vector<uint8_t> cells(map_.surface.size() * 4), turned;
    for (size_t i = 0; i < map_.surface.size(); ++i) {
        const QRgb c = magma((map_.surface[i] - lo) / span);
        std::memcpy(&cells[4 * i], &c, 4);
    }
    int out_rows = 0, out_cols = 0;
    rotate_grid_bgra(cells, rows, cols, rotation_, turned, out_rows, out_cols);
    heat_ = QImage(turned.data(), out_cols, out_rows, out_cols * 4, QImage::Format_RGB32).copy();
}

void BackgroundWindow::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.fillRect(rect(), theme::kViewport);
    p.setPen(theme::kText);
    p.drawText(QRectF(12, 4, width() - 20, 24), Qt::AlignLeft | Qt::AlignVCenter,
               tr("Background / illumination map"));
    if (heat_.isNull()) {
        p.setPen(theme::kMuted);
        p.drawText(rect(), Qt::AlignCenter,
                   busy_          ? tr("Measuring the background…")
                   : map_.skipped ? tr("Image too small for the background map.")
                                  : QString());
        return;
    }

    // Keeps the proportions of the sensor.
    const QRectF room(8, 30, width() - 16, height() - 30 - 26);
    QSizeF size = QSizeF(heat_.size()).scaled(room.size(), Qt::KeepAspectRatio);
    const QRectF area(room.center() - QPointF(size.width() / 2, size.height() / 2), size);
    p.setRenderHints(QPainter::SmoothPixmapTransform | QPainter::Antialiasing);
    p.drawImage(area, heat_);

    // Direction and strength of the gradient.
    const double a = (map_.plane_direction_deg + rotation_) * M_PI / 180;
    const double length = std::min(area.width(), area.height()) * 0.30 *
                          std::clamp(map_.plane_amplitude_rel * 5, 0.2, 1.0);
    const QPointF tip = area.center() + QPointF(std::cos(a), std::sin(a)) * length;
    const QColor arrow(0x00, 0xe6, 0xff);
    p.setPen(QPen(arrow, 3));
    p.drawLine(area.center(), tip);
    p.setPen(Qt::NoPen);
    p.setBrush(arrow);
    p.drawEllipse(tip, 4, 4);

    const auto percent = [](double v) { return QString::number(v * 100, 'f', 0); };
    p.setPen(theme::kCaption);
    p.drawText(QRectF(10, height() - 24, width() - 16, 20), Qt::AlignLeft | Qt::AlignVCenter,
               tr("Falloff %1 %   Gradient %2 % at %3°   Asymmetry %4   Corner glow %5σ")
                   .arg(percent(map_.radial_drop), percent(map_.plane_amplitude_rel),
                        QString::number(map_.plane_direction_deg, 'f', 0),
                        QString::number(map_.azim_aniso, 'f', 2),
                        QString::number(map_.corner_excess_max, 'f', 0)));
}

}  // namespace nux
