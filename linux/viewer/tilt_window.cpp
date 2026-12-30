#include "tilt_window.h"

#include "InspectRotation.h"
#include "theme.h"

#include <QPainter>

#include <algorithm>
#include <limits>

namespace nux {
namespace {

constexpr double kGain = 3.0;   // exaggerates the lean so that a few percent show

}  // namespace

TiltWindow::TiltWindow(QWidget* parent)
    : ToolWindow(tr("Tilt"), QStringLiteral("Tilt"), {320, 350}, parent) {
    setMinimumSize(240, 260);
}

void TiltWindow::set_tilt(const fitsx::TiltResult& t) {
    tilt_ = t;
    update();
}

void TiltWindow::clear() { set_tilt({}); }

void TiltWindow::set_rotation(int degrees) {
    rotation_ = degrees;
    update();
}

void TiltWindow::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.fillRect(rect(), theme::kViewport);
    p.setPen(theme::kText);
    if (!tilt_.success || tilt_.cells.size() != 9) {
        p.drawText(rect(), Qt::AlignCenter, tr("No stars analysed"));
        return;
    }

    const QFont normal = font();
    QFont head = normal;
    head.setBold(true);
    p.setFont(head);
    p.drawText(QRectF(14, 8, width() - 22, 26), Qt::AlignLeft | Qt::AlignVCenter,
               tr("Tilt %1 %      Curvature %2 %")
                   .arg(QString::number(tilt_.tilt_pct, 'f', 1), QString::number(tilt_.curvature_pct, 'f', 1)));
    p.setFont(normal);

    // A centred square, small enough for the stretched corners and their labels.
    const double top = 46, bottom = 30, inset = 34;
    const double side = std::max(40.0, std::min(width() - 2 * inset, height() - top - bottom - inset) * 0.62);
    const QPointF mid(width() / 2.0, top + (height() - top - bottom) / 2);
    const double h = side / 2;

    // Corners clockwise from the top left, then the centre; each one shows the
    // sensor zone that is there on screen with the current rotation.
    const auto cell = [&](int row, int col) -> const fitsx::TiltCell& {
        return tilt_.cells[static_cast<size_t>(disp_to_src_index(row, col, 3, rotation_))];
    };
    const fitsx::TiltCell* cells[5] = {&cell(0, 0), &cell(0, 2), &cell(2, 2), &cell(2, 0), &cell(1, 1)};
    const QPointF nominal[5] = {{-h, -h}, {h, -h}, {h, h}, {-h, h}, {0, 0}};
    const QPointF label[5] = {{8, 8}, {-52, 8}, {-52, -24}, {8, -24}, {-22, 10}};

    double sharpest = std::numeric_limits<double>::max(), mean = 0;
    int corners = 0;
    for (int k = 0; k < 5; ++k) {
        if (cells[k]->count <= 0) continue;
        sharpest = std::min(sharpest, cells[k]->hfr_median);
        if (k < 4) {
            mean += cells[k]->hfr_median;
            ++corners;
        }
    }
    if (corners > 0) mean /= corners;

    // Each corner moves by its HFR excess over the mean of the corners, so the
    // shape leans towards the soft side and stays centred.
    QPointF at[5];
    for (int k = 0; k < 5; ++k) {
        double f = 1.0;
        if (k < 4 && cells[k]->count > 0 && mean > 0)
            f = std::clamp(1.0 + kGain * (cells[k]->hfr_median - mean) / mean, 0.60, 1.55);
        at[k] = mid + nominal[k] * f;
    }

    p.setRenderHint(QPainter::Antialiasing);
    QColor line = theme::kAccent;
    line.setAlphaF(0.28f);
    p.setPen(QPen(line, 1));
    p.drawRect(QRectF(mid - QPointF(h, h), QSizeF(side, side)));
    line.setAlphaF(0.95f);
    p.setPen(QPen(line, 1.4));
    p.drawPolygon(at, 4);
    p.drawLine(at[0], at[2]);
    p.drawLine(at[1], at[3]);

    for (int k = 0; k < 5; ++k) {
        const bool known = cells[k]->count > 0;
        const float excess = known && sharpest > 0
            ? static_cast<float>((cells[k]->hfr_median - sharpest) / (0.20 * sharpest)) : 0.0f;
        p.setPen(Qt::NoPen);
        p.setBrush(known ? theme::quality_color(excess) : theme::kDisabled);
        p.drawEllipse(at[k], known ? 6 : 3.5, known ? 6 : 3.5);
        if (!known) continue;
        p.setPen(theme::kText);
        p.drawText(QRectF(at[k] + label[k], QSizeF(46, 18)),
                   label[k].x() > 0 ? Qt::AlignLeft : k == 4 ? Qt::AlignHCenter : Qt::AlignRight,
                   QString::number(cells[k]->hfr_median, 'f', 2));
    }

    p.setPen(theme::kMuted);
    p.drawText(QRectF(10, height() - 26, width() - 20, 20), Qt::AlignLeft | Qt::AlignVCenter,
               tr("HFR (px) · green = sharp, red = soft"));
}

}  // namespace nux
