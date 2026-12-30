#pragma once

#include "fits_core/analysis.h"
#include "tool_window.h"

namespace nux {

// Star size at the corners against the centre, drawn as a leaning square.
class TiltWindow : public ToolWindow {
    Q_OBJECT
public:
    explicit TiltWindow(QWidget* parent);

    void set_tilt(const fitsx::TiltResult& t);
    void clear();
    void set_rotation(int degrees);

protected:
    void paintEvent(QPaintEvent*) override;

private:
    fitsx::TiltResult tilt_;
    int rotation_ = 0;
};

}  // namespace nux
