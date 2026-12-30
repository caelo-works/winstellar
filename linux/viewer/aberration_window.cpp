#include "aberration_window.h"

#include "InspectRotation.h"
#include "fits_core/pixmath.h"
#include "theme.h"

#include <QHBoxLayout>
#include <QPainter>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace nux {
namespace {

constexpr int kBar = 40;
constexpr int kGap = 6;
constexpr int kStarGap = 4;    // between the four stars of a zone
constexpr int kStamp = fitsx::kPsfStamp;

// Star stamp with an asinh stretch, so that the faint wings show.
QImage star_stamp(const fitsx::FitsImage& img, int ox, int oy, int rotation) {
    constexpr size_t n = static_cast<size_t>(kStamp) * kStamp;
    std::vector<float> v(n);
    for (int y = 0; y < kStamp; ++y)
        for (int x = 0; x < kStamp; ++x)
            v[static_cast<size_t>(y) * kStamp + static_cast<size_t>(x)] = luma_at(img, ox + x, oy + y);
    std::vector<float> sorted = v;
    std::nth_element(sorted.begin(), sorted.begin() + n / 2, sorted.end());
    const float background = sorted[n / 2];
    for (auto& s : v) s = std::max(0.0f, s - background);
    sorted = v;
    const auto high = sorted.begin() + static_cast<std::ptrdiff_t>(0.995 * (n - 1));
    std::nth_element(sorted.begin(), high, sorted.end());
    const float scale = std::max(*high, 1e-6f) * 0.15f;
    const float top = std::asinh(1.0f / 0.15f);

    std::vector<uint8_t> bgra(n * 4, 255), turned;
    for (size_t i = 0; i < n; ++i) {
        const float g = std::clamp(std::asinh(v[i] / scale) / top, 0.0f, 1.0f);
        std::fill_n(&bgra[4 * i], 3, static_cast<uint8_t>(g * 255.0f + 0.5f));
    }
    rotate_bgra_square(bgra, kStamp, rotation, turned);
    return QImage(turned.data(), kStamp, kStamp, kStamp * 4, QImage::Format_RGB32).copy();
}

QString axis_name(fitsx::PsfAxis a) {
    switch (a) {
        case fitsx::PsfAxis::Ref:        return AberrationWindow::tr("ref");
        case fitsx::PsfAxis::Radial:     return AberrationWindow::tr("radial");
        case fitsx::PsfAxis::Tangential: return AberrationWindow::tr("tang.");
        case fitsx::PsfAxis::Oblique:    return AberrationWindow::tr("oblique");
        case fitsx::PsfAxis::None:       break;
    }
    return {};
}

}  // namespace

AberrationWindow::AberrationWindow(QWidget* parent)
    : ToolWindow(tr("Aberration Inspector"), QStringLiteral("Aberration"),
                 {3 * 178 + 4 * kGap, 3 * 178 + 4 * kGap + kBar}, parent) {
    setMinimumSize(260, 260 + kBar);
    const auto button = [&](const QString& text, const QString& tip) {
        auto* b = new QToolButton(this);
        b->setText(text);
        b->setToolTip(tip);
        b->setCheckable(true);
        return b;
    };
    grid3_     = button(tr("3×3"), tr("Nine zones"));
    grid5_     = button(tr("5×5"), tr("Twenty-five zones"));
    visual_    = button(tr("Visual"), tr("Crops of the picture as displayed"));
    inspected_ = button(tr("Inspected"), tr("Measured stars: shape, elongation and direction"));

    auto* bar = new QHBoxLayout;
    bar->setContentsMargins(4, 2, 4, 2);
    bar->setSpacing(1);
    bar->addWidget(grid3_);
    bar->addWidget(grid5_);
    bar->addSpacing(12);
    bar->addWidget(visual_);
    bar->addWidget(inspected_);
    bar->addStretch();
    auto* box = new QVBoxLayout(this);
    box->setContentsMargins(0, 0, 0, 0);
    box->addLayout(bar);
    box->addStretch();

    connect(grid3_, &QToolButton::clicked, this, [this] { set_grid(3); });
    connect(grid5_, &QToolButton::clicked, this, [this] { set_grid(5); });
    connect(visual_, &QToolButton::clicked, this, [this] { set_mode(Mode::Visual); });
    connect(inspected_, &QToolButton::clicked, this, [this] { set_mode(Mode::Inspected); });
    grid3_->setChecked(true);
    visual_->setChecked(true);
}

void AberrationWindow::set_grid(int grid) {
    grid3_->setChecked(grid == 3);
    grid5_->setChecked(grid == 5);
    if (grid == grid_) return;
    grid_ = grid;
    plate_ = {};
    plate_known_ = false;
    rebuild_zones();
    if (needs_plate()) Q_EMIT plate_needed();
}

void AberrationWindow::set_mode(Mode mode) {
    visual_->setChecked(mode == Mode::Visual);
    inspected_->setChecked(mode == Mode::Inspected);
    if (mode == mode_) return;
    mode_ = mode;
    update();
    if (needs_plate()) Q_EMIT plate_needed();
}

void AberrationWindow::set_image(std::shared_ptr<const fitsx::FitsImage> img,
                                 std::shared_ptr<const RenderedFrame> frame) {
    if (img != img_) {
        plate_ = {};
        plate_known_ = false;
    }
    img_ = std::move(img);
    frame_ = std::move(frame);
    rebuild_zones();
}

void AberrationWindow::set_frame(std::shared_ptr<const RenderedFrame> frame) {
    frame_ = std::move(frame);
    update();
}

void AberrationWindow::set_rotation(int degrees) {
    if (degrees == rotation_) return;
    rotation_ = degrees;
    rebuild_zones();   // the stars themselves do not need measuring again
}

bool AberrationWindow::needs_plate() const {
    return mode_ == Mode::Inspected && img_ && !img_->empty() && !plate_known_;
}

void AberrationWindow::set_plate(fitsx::PsfPlate plate) {
    plate_ = std::move(plate);
    plate_known_ = true;
    rebuild_zones();
}

void AberrationWindow::rebuild_zones() {
    zones_.clear();
    update();
    const auto count = static_cast<size_t>(grid_ * grid_);
    if (!img_ || !plate_.success || plate_.zones.size() != count) return;
    zones_.resize(count);
    for (int row = 0; row < grid_; ++row)
        for (int col = 0; col < grid_; ++col) {
            const auto& from = plate_.zones[static_cast<size_t>(disp_to_src_index(row, col, grid_, rotation_))];
            Zone& zone = zones_[static_cast<size_t>(row * grid_ + col)];
            for (const auto& s : from.stars) {
                float x = 0, y = 0;
                rotate_pt(s.x0, s.y0, kStamp, rotation_, x, y);
                zone.stars.push_back({star_stamp(*img_, s.ox, s.oy, rotation_), QPointF(x + 0.5, y + 0.5),
                                      s.pa * 180 / M_PI + rotation_, 2.5 * s.siga, 2.5 * s.sigb});
            }
            if (!zone.stars.empty())
                zone.label = QStringLiteral("e%1  c%2  %3")
                                 .arg(QString::number(from.elong_median, 'f', 2),
                                      QString::number(from.ecc_median, 'f', 2), axis_name(from.axis));
        }
}

void AberrationWindow::paint_visual(QPainter& p, const QRectF& cell, int row, int col) const {
    const QImage& full = frame_->full();
    const int w = full.width(), h = full.height();
    // As many image pixels as the tile has screen pixels, within reason.
    int side = std::clamp(static_cast<int>(cell.width() * devicePixelRatioF()), 48, 320);
    side = std::min({side, std::max(1, w / grid_), std::max(1, h / grid_)});
    int sr = 0, sc = 0;
    disp_to_src_cell(row, col, grid_, rotation_, sr, sc);
    const QRect from(sc * (w - side) / (grid_ - 1), sr * (h - side) / (grid_ - 1), side, side);
    const QImage tile(full.constScanLine(from.y()) + 4 * static_cast<qsizetype>(from.x()), side, side,
                      full.bytesPerLine(), full.format());
    p.save();
    p.translate(cell.center());
    p.rotate(rotation_);
    p.drawImage(QRectF(-cell.width() / 2, -cell.height() / 2, cell.width(), cell.height()), tile);
    p.restore();
}

void AberrationWindow::paint_inspected(QPainter& p, const QRectF& cell, const Zone& zone) const {
    const double side = (cell.width() - kStarGap) / 2, scale = side / kStamp;
    for (size_t slot = 0; slot < 4; ++slot) {
        const QRectF r(cell.x() + static_cast<double>(slot % 2) * (side + kStarGap),
                       cell.y() + static_cast<double>(slot / 2) * (side + kStarGap), side, side);
        if (slot >= zone.stars.size()) {
            p.fillRect(r, QColor(0x16, 0x1a, 0x20));
            continue;
        }
        const Star& s = zone.stars[slot];
        p.drawImage(r, s.stamp);
        p.save();
        p.setClipRect(r);
        p.setRenderHint(QPainter::Antialiasing);
        p.translate(r.topLeft() + s.centre * scale);
        p.setPen(QPen(QColor(0xff, 0x4f, 0x4f), 1));
        p.drawLine(QPointF(-4, 0), QPointF(4, 0));
        p.drawLine(QPointF(0, -4), QPointF(0, 4));
        p.rotate(s.angle);
        p.setPen(QPen(QColor(0x00, 0xdb, 0xff), 1.4));
        p.drawEllipse(QPointF(0, 0), std::max(1.5, s.major * scale), std::max(1.5, s.minor * scale));
        p.restore();
    }
    if (zone.label.isEmpty()) return;
    const QRectF strip(cell.x(), cell.bottom() - 17, cell.width(), 17);
    p.fillRect(strip, QColor(0, 0, 0, 130));
    p.setPen(theme::kCaption);
    p.drawText(strip.adjusted(4, 0, -2, 0), Qt::AlignLeft | Qt::AlignVCenter, zone.label);
}

void AberrationWindow::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.fillRect(rect(), theme::kWindow);
    const QRectF room(0, kBar, width(), height() - kBar);
    p.fillRect(room, theme::kViewport);

    const bool ready = mode_ == Mode::Visual ? frame_ && !frame_->empty() : !zones_.empty();
    if (!ready) {
        p.setPen(theme::kMuted);
        p.drawText(room, Qt::AlignCenter,
                   !img_                                       ? QString()
                   : mode_ == Mode::Inspected && !plate_known_ ? tr("Measuring stars…")
                                                               : tr("Not enough stars to measure."));
        return;
    }

    QFont small = font();
    small.setPointSizeF(small.pointSizeF() * (grid_ == 5 ? 0.75 : 0.9));
    p.setFont(small);
    const double tile = std::max(24.0, std::floor(std::min(room.width(), room.height()) - (grid_ + 1) * kGap) / grid_);
    const double total = grid_ * tile + (grid_ - 1) * kGap;
    const QPointF origin(room.center() - QPointF(total / 2, total / 2));
    for (int row = 0; row < grid_; ++row)
        for (int col = 0; col < grid_; ++col) {
            const QRectF cell(origin + QPointF(col * (tile + kGap), row * (tile + kGap)), QSizeF(tile, tile));
            if (mode_ == Mode::Visual) paint_visual(p, cell, row, col);
            else paint_inspected(p, cell, zones_[static_cast<size_t>(row * grid_ + col)]);
            const bool centre = row == grid_ / 2 && col == grid_ / 2;
            p.setPen(QPen(centre ? theme::kAccent : theme::kLine, 1));
            p.setBrush(Qt::NoBrush);
            p.drawRect(cell);
        }
}

}  // namespace nux
