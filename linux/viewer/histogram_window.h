#pragma once

#include "fits_core/fits_image.h"
#include "tool_window.h"

#include <array>
#include <memory>

class QPushButton;

namespace nux {

class HistogramCanvas;

// Histogram of the linear data with three handles: shadows, midtone, highlights.
class HistogramWindow : public ToolWindow {
    Q_OBJECT
public:
    explicit HistogramWindow(QWidget* parent);

    void set_image(std::shared_ptr<const fitsx::FitsImage> img);
    void set_params(const fitsx::StretchParams& p);
    [[nodiscard]] fitsx::StretchParams params() const;

Q_SIGNALS:
    void params_edited(const fitsx::StretchParams& p);
    void auto_requested();
    void raw_requested();

private:
    HistogramCanvas* canvas_;
};

class HistogramCanvas : public QWidget {
    Q_OBJECT
public:
    explicit HistogramCanvas(QWidget* parent);

    void set_image(std::shared_ptr<const fitsx::FitsImage> img);
    void set_params(const fitsx::StretchParams& p);
    [[nodiscard]] const fitsx::StretchParams& params() const { return params_; }

    enum class Handle { None, Shadows, Midtone, Highlights };
    [[nodiscard]] QPointF handle_position(Handle h) const;

Q_SIGNALS:
    void params_edited(const fitsx::StretchParams& p);

protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;

private:
    [[nodiscard]] QRectF plot() const;
    [[nodiscard]] float value_of(Handle h) const;    // position in [0, 1]
    [[nodiscard]] Handle handle_at(QPointF p) const;
    void drag_to(double x);
    void compute_bins();

    std::shared_ptr<const fitsx::FitsImage> img_;
    fitsx::StretchParams params_;
    std::array<float, 256> bins_{};   // 0..1, log scale
    bool bins_valid_ = false;         // computed when first painted
    Handle dragged_ = Handle::None;
};

}  // namespace nux
