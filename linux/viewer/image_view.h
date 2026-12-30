#pragma once

#include "fits_core/analysis.h"
#include "frame.h"

#include <QTimer>
#include <QWidget>

#include <memory>

namespace nux {

// The picture: zoom, pan, rotation, star markers, loading spinner.
//
// All geometry is in physical pixels, so 100 % means one image pixel per screen
// pixel whatever the desktop scale factor.
class ImageView : public QWidget {
    Q_OBJECT
public:
    explicit ImageView(QWidget* parent = nullptr);

    void show_frame(std::shared_ptr<const RenderedFrame> frame);    // new image: fit
    void replace_frame(std::shared_ptr<const RenderedFrame> frame); // same image, new stretch
    void show_message(const QString& text);                         // instead of an image
    void set_loading(bool on);

    void set_stars(std::shared_ptr<const fitsx::DetailedAnalysis> stars);
    void set_show_stars(bool on);

    [[nodiscard]] bool has_frame() const { return frame_ != nullptr; }
    [[nodiscard]] double zoom() const { return zoom_; }
    [[nodiscard]] int rotation() const { return rotation_; }

    void zoom_to_fit();
    void zoom_actual();
    void zoom_by(double factor);                     // around the centre
    void zoom_at(double factor, QPointF anchor);     // anchor in physical pixels
    void rotate(int degrees);                        // clockwise

    // Position in the image of a point of the widget, both in physical pixels.
    [[nodiscard]] QPointF to_image(QPointF p) const;
    [[nodiscard]] QPointF from_image(QPointF p) const;

Q_SIGNALS:
    void view_changed();

protected:
    void paintEvent(QPaintEvent*) override;
    void resizeEvent(QResizeEvent*) override;
    void wheelEvent(QWheelEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    bool event(QEvent*) override;

private:
    [[nodiscard]] QSizeF view_size() const;
    [[nodiscard]] QSizeF rotated_size() const;       // image size as displayed
    [[nodiscard]] double fit_zoom() const;
    [[nodiscard]] QTransform image_to_view() const;
    void set_zoom(double zoom, QPointF anchor);
    void clamp();
    void draw_stars(QPainter& p, const QTransform& t);
    void draw_spinner(QPainter& p);

    std::shared_ptr<const RenderedFrame> frame_;
    std::shared_ptr<const fitsx::DetailedAnalysis> stars_;
    bool show_stars_ = false;
    QString message_;

    double zoom_ = 1.0;
    bool fit_ = true;          // follow the window size until the user zooms
    QPointF offset_;           // image pixels, screen axes: view centre - image centre
    int rotation_ = 0;

    bool dragging_ = false;
    QPointF drag_from_, drag_offset_;

    bool loading_ = false;
    QTimer spinner_delay_, spinner_;
    int spinner_step_ = 0;
};

}  // namespace nux
