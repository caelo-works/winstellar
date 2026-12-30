#pragma once

#include "fits_core/background.h"
#include "tool_window.h"

#include <QImage>

namespace nux {

// Illumination of the sky background: vignetting, gradients, glow.
class BackgroundWindow : public ToolWindow {
    Q_OBJECT
public:
    explicit BackgroundWindow(QWidget* parent);

    void set_map(const fitsx::BackgroundMap& m);
    void set_busy();
    void clear();
    void set_rotation(int degrees);

protected:
    void paintEvent(QPaintEvent*) override;

private:
    void rebuild();

    fitsx::BackgroundMap map_;
    bool busy_ = false;
    int rotation_ = 0;
    QImage heat_;
};

}  // namespace nux
