#include "image_view.h"

#include "theme.h"

#include <QEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>

namespace nux {
namespace {

constexpr double kMaxZoom = 64.0;
constexpr double kWheelStep = 1.15;
constexpr int kSpinnerDelayMs = 150;   // quick loads show no spinner at all

}  // namespace

ImageView::ImageView(QWidget* parent) : QWidget(parent) {
    setAttribute(Qt::WA_OpaquePaintEvent);
    setMinimumSize(200, 150);
    setFocusPolicy(Qt::StrongFocus);
    message_ = tr("Open a frame with Ctrl+O, or drop a FITS, XISF or camera RAW file here");

    spinner_delay_.setSingleShot(true);
    spinner_delay_.setInterval(kSpinnerDelayMs);
    connect(&spinner_delay_, &QTimer::timeout, this, [this] {
        spinner_.start();
        update();
    });
    spinner_.setInterval(80);
    connect(&spinner_, &QTimer::timeout, this, [this] {
        spinner_step_ = (spinner_step_ + 1) % 8;
        update();
    });
}

void ImageView::show_frame(std::shared_ptr<const RenderedFrame> frame) {
    frame_ = frame && !frame->empty() ? std::move(frame) : nullptr;
    stars_.reset();
    message_.clear();
    zoom_to_fit();
}

void ImageView::replace_frame(std::shared_ptr<const RenderedFrame> frame) {
    if (!frame_ || !frame || frame->empty() || frame->full().size() != frame_->full().size()) return;
    frame_ = std::move(frame);
    update();
}

void ImageView::show_message(const QString& text) {
    frame_.reset();
    stars_.reset();
    message_ = text;
    update();
    Q_EMIT view_changed();
}

void ImageView::set_loading(bool on) {
    if (on == loading_) return;
    loading_ = on;
    if (on) {
        spinner_delay_.start();
    } else {
        spinner_delay_.stop();
        spinner_.stop();
        update();
    }
}

void ImageView::set_stars(std::shared_ptr<const fitsx::DetailedAnalysis> stars) {
    stars_ = std::move(stars);
    if (show_stars_) update();
}

void ImageView::set_show_stars(bool on) {
    show_stars_ = on;
    update();
}

// ---- Geometry --------------------------------------------------------------

QSizeF ImageView::view_size() const { return QSizeF(size()) * devicePixelRatioF(); }

QSizeF ImageView::rotated_size() const {
    if (!frame_) return {};
    const QSizeF s = frame_->full().size();
    return rotation_ % 180 ? s.transposed() : s;
}

double ImageView::fit_zoom() const {
    const QSizeF v = view_size(), i = rotated_size();
    if (i.isEmpty() || v.isEmpty()) return 1.0;
    return std::min(v.width() / i.width(), v.height() / i.height());
}

QTransform ImageView::image_to_view() const {
    const QSizeF v = view_size(), r = rotated_size(), full = frame_ ? QSizeF(frame_->full().size()) : r;
    // Whole pixels for the corner of the picture: at 100 % this is the
    // difference between exact pixels and a half-pixel blur.
    const double left = std::round(v.width()  / 2 - (offset_.x() + r.width()  / 2) * zoom_);
    const double top  = std::round(v.height() / 2 - (offset_.y() + r.height() / 2) * zoom_);
    QTransform t;
    t.translate(left, top);
    t.scale(zoom_, zoom_);
    t.translate(r.width() / 2, r.height() / 2);
    t.rotate(rotation_);
    t.translate(-full.width() / 2, -full.height() / 2);
    return t;
}

QPointF ImageView::to_image(QPointF p) const { return image_to_view().inverted().map(p); }
QPointF ImageView::from_image(QPointF p) const { return image_to_view().map(p); }

void ImageView::clamp() {
    const QSizeF v = view_size(), r = rotated_size();
    const double mx = std::max(0.0, (r.width()  - v.width()  / zoom_) / 2);
    const double my = std::max(0.0, (r.height() - v.height() / zoom_) / 2);
    offset_.setX(std::clamp(offset_.x(), -mx, mx));
    offset_.setY(std::clamp(offset_.y(), -my, my));
}

void ImageView::set_zoom(double zoom, QPointF anchor) {
    if (!frame_) return;
    // A frame smaller than the window may still go down to its actual size.
    const double fit = fit_zoom();
    zoom = std::clamp(zoom, std::min(fit, 1.0), std::max(kMaxZoom, fit));
    const QSizeF v = view_size();
    const QPointF from_centre = anchor - QPointF(v.width() / 2, v.height() / 2);
    offset_ += from_centre / zoom_ - from_centre / zoom;
    zoom_ = zoom;
    fit_ = false;
    clamp();
    update();
    Q_EMIT view_changed();
}

void ImageView::zoom_to_fit() {
    fit_ = true;
    zoom_ = fit_zoom();
    offset_ = {};
    update();
    Q_EMIT view_changed();
}

void ImageView::zoom_actual() {
    const QSizeF v = view_size();
    set_zoom(1.0, QPointF(v.width() / 2, v.height() / 2));
}

void ImageView::zoom_by(double factor) {
    const QSizeF v = view_size();
    zoom_at(factor, QPointF(v.width() / 2, v.height() / 2));
}

void ImageView::zoom_at(double factor, QPointF anchor) { set_zoom(zoom_ * factor, anchor); }

void ImageView::rotate(int degrees) {
    if (!frame_) return;
    rotation_ = ((rotation_ + degrees) % 360 + 360) % 360;
    // Keep the same part of the sky in the middle.
    offset_ = QTransform().rotate(degrees).map(offset_);
    if (fit_) zoom_ = fit_zoom();
    zoom_ = std::max(zoom_, std::min(fit_zoom(), 1.0));
    clamp();
    update();
    Q_EMIT view_changed();
}

// ---- Events ----------------------------------------------------------------

bool ImageView::event(QEvent* e) {
    if (e->type() == QEvent::DevicePixelRatioChange) {
        if (fit_) zoom_to_fit();
        else { clamp(); update(); }
    }
    return QWidget::event(e);
}

void ImageView::resizeEvent(QResizeEvent*) {
    if (!frame_) return;
    if (fit_) {
        zoom_to_fit();
        return;
    }
    zoom_ = std::max(zoom_, std::min(fit_zoom(), 1.0));
    clamp();
    Q_EMIT view_changed();
}

void ImageView::wheelEvent(QWheelEvent* e) {
    // Touchpads report fractions of a notch.
    const double notches = e->angleDelta().y() / 120.0;
    if (notches != 0.0) zoom_at(std::pow(kWheelStep, notches), e->position() * devicePixelRatioF());
    e->accept();
}

void ImageView::mousePressEvent(QMouseEvent* e) {
    if (e->button() != Qt::LeftButton || !frame_) return;
    dragging_ = true;
    drag_from_ = e->position();
    drag_offset_ = offset_;
    setCursor(Qt::ClosedHandCursor);
}

void ImageView::mouseMoveEvent(QMouseEvent* e) {
    if (!dragging_) return;
    offset_ = drag_offset_ - (e->position() - drag_from_) * devicePixelRatioF() / zoom_;
    clamp();
    update();
}

void ImageView::mouseReleaseEvent(QMouseEvent* e) {
    if (e->button() != Qt::LeftButton) return;
    dragging_ = false;
    unsetCursor();
}

// ---- Painting --------------------------------------------------------------

void ImageView::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.fillRect(rect(), theme::kViewport);

    if (frame_) {
        p.save();
        p.scale(1.0 / devicePixelRatioF(), 1.0 / devicePixelRatioF());
        const QTransform t = image_to_view();

        const int k = frame_->level_for(zoom_);
        const QImage& level = frame_->levels[static_cast<size_t>(k)];
        const double px = 1 << k;   // image pixels per pixel of this level

        // Hand Qt only the visible part: its scaler works in 16.16 fixed point
        // and breaks beyond 32767 source pixels, which mosaics do reach.
        const QRectF seen = t.inverted().mapRect(QRectF(QPointF(0, 0), view_size()));
        const QRect part = QRectF(seen.x() / px, seen.y() / px, seen.width() / px, seen.height() / px)
                               .toAlignedRect().adjusted(-2, -2, 2, 2).intersected(level.rect());
        if (!part.isEmpty()) {
            const QImage tile(level.constScanLine(part.y()) + 4 * static_cast<qsizetype>(part.x()),
                              part.width(), part.height(), level.bytesPerLine(), level.format());
            p.save();
            p.setTransform(t, true);
            p.scale(px, px);
            p.setRenderHint(QPainter::SmoothPixmapTransform, zoom_ * px != 1.0);
            p.drawImage(part.topLeft(), tile);
            p.restore();
        }
        if (show_stars_ && stars_ && stars_->success) draw_stars(p, t);
        p.restore();
    } else if (!message_.isEmpty() && !spinner_.isActive()) {
        p.setPen(theme::kMuted);
        p.drawText(rect().adjusted(24, 24, -24, -24), Qt::AlignCenter | Qt::TextWordWrap, message_);
    }

    if (spinner_.isActive()) draw_spinner(p);
}

void ImageView::draw_stars(QPainter& p, const QTransform& t) {
    const double dpr = devicePixelRatioF();
    const QRectF view(QPointF(0, 0), view_size());
    p.setRenderHint(QPainter::Antialiasing);
    p.setBrush(Qt::NoBrush);
    for (const auto& s : stars_->stars) {
        // +0.5: centroids count from the centre of the first pixel.
        const QPointF c = t.map(QPointF(s.x + 0.5, s.y + 0.5));
        const double r = std::clamp(2.0 * s.hfr * zoom_, 3.0 * dpr, 40.0 * dpr);
        if (!view.adjusted(-r, -r, r, r).contains(c)) continue;
        QColor color = theme::quality_color(s.ecc);
        color.setAlphaF(0.9f);
        p.setPen(QPen(color, 1.4 * dpr));
        p.drawEllipse(c, r, r);
    }
}

void ImageView::draw_spinner(QPainter& p) {
    p.fillRect(rect(), QColor(0, 0, 0, 140));
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen);
    const QPointF c = QRectF(rect()).center();
    for (int i = 0; i < 8; ++i) {
        QColor color = theme::kAccent;
        color.setAlphaF(1.0f - 0.11f * static_cast<float>((spinner_step_ - i + 8) % 8));
        p.setBrush(color);
        const double a = i * M_PI / 4;
        p.drawEllipse(c + QPointF(std::cos(a), std::sin(a)) * 20.0, 3.5, 3.5);
    }
}

}  // namespace nux
