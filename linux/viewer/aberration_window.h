#pragma once

#include "fits_core/fits_image.h"
#include "fits_core/psf.h"
#include "frame.h"
#include "tool_window.h"

#include <QImage>

#include <memory>
#include <vector>

class QToolButton;

namespace nux {

// The corners, edges and centre of the frame side by side, either as displayed
// ("Visual") or as measured stars ("Inspected").
class AberrationWindow : public ToolWindow {
    Q_OBJECT
public:
    enum class Mode { Visual, Inspected };

    explicit AberrationWindow(QWidget* parent);

    [[nodiscard]] int grid() const { return grid_; }
    [[nodiscard]] Mode mode() const { return mode_; }
    void set_grid(int grid);
    void set_mode(Mode mode);

    void set_image(std::shared_ptr<const fitsx::FitsImage> img, std::shared_ptr<const RenderedFrame> frame);
    void set_frame(std::shared_ptr<const RenderedFrame> frame);   // same image, new stretch
    void set_rotation(int degrees);

    // True when "Inspected" is shown and its stars are not measured yet. The
    // measuring takes seconds: the main window does it in the background.
    [[nodiscard]] bool needs_plate() const;
    void set_plate(fitsx::PsfPlate plate);

Q_SIGNALS:
    void plate_needed();

protected:
    void paintEvent(QPaintEvent*) override;

private:
    struct Star {
        QImage stamp;               // already turned like the main view
        QPointF centre;             // in stamp pixels
        double angle = 0;           // degrees
        double major = 0, minor = 0;
    };
    struct Zone {
        std::vector<Star> stars;
        QString label;
    };

    void rebuild_zones();
    void paint_visual(QPainter& p, const QRectF& cell, int row, int col) const;
    void paint_inspected(QPainter& p, const QRectF& cell, const Zone& zone) const;

    QToolButton *grid3_, *grid5_, *visual_, *inspected_;
    int grid_ = 3;
    Mode mode_ = Mode::Visual;
    int rotation_ = 0;
    std::shared_ptr<const fitsx::FitsImage> img_;
    std::shared_ptr<const RenderedFrame> frame_;
    fitsx::PsfPlate plate_;
    bool plate_known_ = false;      // measured for this image and grid, stars or not
    std::vector<Zone> zones_;       // in display order
};

}  // namespace nux
