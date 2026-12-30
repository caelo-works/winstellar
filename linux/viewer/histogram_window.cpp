#include "histogram_window.h"

#include "theme.h"

#include <QHBoxLayout>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace nux {
namespace {

constexpr float kMinGap = 0.001f;       // shadows and highlights never meet
constexpr double kStrip = 22;           // band under the plot holding the handles
constexpr double kMargin = 10;          // so that the end handles are not cut
constexpr size_t kMaxSamples = 8'000'000;   // plenty for 256 bins

}  // namespace

HistogramCanvas::HistogramCanvas(QWidget* parent) : QWidget(parent) {
    setMinimumSize(220, 120);
    setMouseTracking(true);
}

void HistogramCanvas::set_image(std::shared_ptr<const fitsx::FitsImage> img) {
    img_ = std::move(img);
    bins_valid_ = false;
    update();
}

void HistogramCanvas::set_params(const fitsx::StretchParams& p) {
    params_ = p;
    update();
}

void HistogramCanvas::compute_bins() {
    bins_valid_ = true;
    bins_.fill(0.0f);
    if (!img_ || img_->empty()) return;
    const double lo = img_->source_min, span = img_->source_max - lo;
    if (!(span > 0)) return;
    const size_t n = img_->data.size();
    const size_t step = std::max<size_t>(1, n / kMaxSamples) | 1;   // odd: visits both CFA columns
    std::array<size_t, 256> count{};
    const double k = 255.0 / span;
    for (size_t i = 0; i < n; i += step) {
        const double v = (img_->data[i] - lo) * k;
        if (v >= 0 && v <= 255.0) ++count[static_cast<size_t>(v)];
    }
    const double peak = std::log1p(static_cast<double>(*std::max_element(count.begin(), count.end())));
    if (peak <= 0) return;
    for (size_t i = 0; i < bins_.size(); ++i)
        bins_[i] = static_cast<float>(std::log1p(static_cast<double>(count[i])) / peak);
}

QRectF HistogramCanvas::plot() const {
    return QRectF(kMargin, 6, width() - 2 * kMargin, height() - 6 - kStrip);
}

float HistogramCanvas::value_of(Handle h) const {
    switch (h) {
        case Handle::Shadows:    return params_.shadows;
        case Handle::Highlights: return params_.highlights;
        case Handle::Midtone:
            return params_.shadows + params_.midtone * (params_.highlights - params_.shadows);
        case Handle::None: break;
    }
    return 0.0f;
}

QPointF HistogramCanvas::handle_position(Handle h) const {
    const QRectF r = plot();
    return {r.left() + value_of(h) * r.width(), r.bottom() + kStrip / 2};
}

HistogramCanvas::Handle HistogramCanvas::handle_at(QPointF p) const {
    // Midtone first: after an auto stretch it sits right on top of shadows.
    Handle best = Handle::None;
    double best_d = 10.0;
    for (Handle h : {Handle::Midtone, Handle::Shadows, Handle::Highlights}) {
        const double d = std::abs(handle_position(h).x() - p.x());
        if (d < best_d) {
            best_d = d;
            best = h;
        }
    }
    return best;
}

void HistogramCanvas::drag_to(double x) {
    const QRectF r = plot();
    const float v = static_cast<float>(std::clamp((x - r.left()) / r.width(), 0.0, 1.0));
    switch (dragged_) {
        case Handle::Shadows:    params_.shadows = std::min(v, params_.highlights - kMinGap); break;
        case Handle::Highlights: params_.highlights = std::max(v, params_.shadows + kMinGap); break;
        case Handle::Midtone:
            params_.midtone = std::clamp((v - params_.shadows) / (params_.highlights - params_.shadows),
                                         0.001f, 0.999f);
            break;
        case Handle::None: return;
    }
    update();
    Q_EMIT params_edited(params_);
}

void HistogramCanvas::mousePressEvent(QMouseEvent* e) {
    if (e->button() == Qt::LeftButton && img_) dragged_ = handle_at(e->position());
}

void HistogramCanvas::mouseMoveEvent(QMouseEvent* e) {
    if (dragged_ != Handle::None) {
        drag_to(e->position().x());
        return;
    }
    if (img_ && handle_at(e->position()) != Handle::None) setCursor(Qt::SizeHorCursor);
    else unsetCursor();
}

void HistogramCanvas::mouseReleaseEvent(QMouseEvent*) { dragged_ = Handle::None; }

void HistogramCanvas::paintEvent(QPaintEvent*) {
    if (!bins_valid_) compute_bins();
    QPainter p(this);
    p.fillRect(rect(), theme::kWindow);
    const QRectF r = plot();
    p.fillRect(r, theme::kViewport);

    const double bw = r.width() / static_cast<double>(bins_.size());
    for (size_t i = 0; i < bins_.size(); ++i) {
        const double h = bins_[i] * (r.height() - 4);
        p.fillRect(QRectF(r.left() + static_cast<double>(i) * bw, r.bottom() - h, bw + 0.5, h),
                   QColor(0x4f, 0x5b, 0x6a));
    }

    const auto x_of = [&](Handle h) { return handle_position(h).x(); };
    const QColor clipped(0, 0, 0, 115);
    p.fillRect(QRectF(r.left(), r.top(), x_of(Handle::Shadows) - r.left(), r.height()), clipped);
    p.fillRect(QRectF(x_of(Handle::Highlights), r.top(), r.right() - x_of(Handle::Highlights), r.height()),
               clipped);
    p.fillRect(QRectF(r.left(), r.bottom(), r.width(), kStrip), QColor(0x14, 0x18, 0x20));

    p.setRenderHint(QPainter::Antialiasing);
    for (Handle h : {Handle::Shadows, Handle::Highlights, Handle::Midtone}) {
        const QPointF c = handle_position(h);
        p.setPen(QPen(theme::kLine, 1));
        p.drawLine(QPointF(c.x(), r.top()), QPointF(c.x(), r.bottom()));
        QColor color = theme::kAccent;
        if (h == Handle::Midtone) color.setAlphaF(0.7f);
        p.setPen(QPen(theme::kWindow, 1));
        p.setBrush(color);
        p.drawPolygon(QPolygonF({c + QPointF(0, -7), c + QPointF(6, 0), c + QPointF(0, 7), c + QPointF(-6, 0)}));
    }
}

HistogramWindow::HistogramWindow(QWidget* parent)
    : ToolWindow(tr("Histogram"), QStringLiteral("Histogram"), {520, 340}, parent),
      canvas_(new HistogramCanvas(this)) {
    auto* automatic = new QPushButton(tr("Auto"), this);
    auto* raw = new QPushButton(tr("RAW"), this);
    automatic->setToolTip(tr("Auto stretch"));
    raw->setToolTip(tr("No stretch (linear)"));

    auto* buttons = new QHBoxLayout;
    buttons->addStretch();
    buttons->addWidget(raw);
    buttons->addWidget(automatic);
    auto* box = new QVBoxLayout(this);
    box->setContentsMargins(6, 6, 6, 8);
    box->addWidget(canvas_, 1);
    box->addLayout(buttons);

    connect(canvas_, &HistogramCanvas::params_edited, this, &HistogramWindow::params_edited);
    connect(automatic, &QPushButton::clicked, this, &HistogramWindow::auto_requested);
    connect(raw, &QPushButton::clicked, this, &HistogramWindow::raw_requested);
}

void HistogramWindow::set_image(std::shared_ptr<const fitsx::FitsImage> img) { canvas_->set_image(std::move(img)); }
void HistogramWindow::set_params(const fitsx::StretchParams& p) { canvas_->set_params(p); }
fitsx::StretchParams HistogramWindow::params() const { return canvas_->params(); }

}  // namespace nux
