#include "theme.h"

#include <QApplication>
#include <QIconEngine>
#include <QPainter>
#include <QPainterPath>
#include <QPalette>
#include <QPixmap>
#include <QStyleFactory>
#include <QStyleHints>

#include <algorithm>

namespace nux::theme {
namespace {

const char kStyleSheet[] = R"(
QToolBar { background: #0b0d10; border: none; border-bottom: 1px solid #22262c; spacing: 1px; padding: 2px 4px; }
QToolBar::separator { background: #22262c; width: 1px; margin: 7px 5px; }
QToolButton { color: #e0e2e5; background: transparent; border: none; border-bottom: 2px solid transparent;
              padding: 6px 8px 4px 8px; font-weight: 600; }
QToolButton:hover { background: #181c22; color: #7dd3fc; }
QToolButton:pressed { background: #222830; }
QToolButton:checked { color: #7dd3fc; border-bottom: 2px solid #7dd3fc; }
QToolButton:disabled { color: #555b63; }
QToolButton::menu-indicator { image: none; }
QSplitter::handle { background: #22262c; }
QTableView { background: #0b0d10; alternate-background-color: #0f1216; color: #e0e2e5; border: none;
             selection-background-color: #1d3a4a; selection-color: #ffffff; }
QTableView::item { padding: 1px 6px; }
QHeaderView, QTableCornerButton::section { background: #0b0d10; }
QHeaderView::section { background: #0b0d10; color: #8b93a0; border: none; border-right: 1px solid #22262c;
                       border-bottom: 1px solid #22262c; padding: 4px 6px; }
QHeaderView::section:hover { color: #e0e2e5; }
QHeaderView::up-arrow, QHeaderView::down-arrow { subcontrol-origin: margin; subcontrol-position: top center;
                                                 width: 9px; height: 7px; }
QMenu { background: #12151a; color: #e0e2e5; border: 1px solid #2a2f37; padding: 4px; }
QMenu::item { padding: 6px 26px 6px 26px; }
QMenu::item:selected { background: #222830; color: #7dd3fc; }
QMenu::item:disabled { color: #555b63; background: transparent; }
QMenu::separator { height: 1px; background: #2a2f37; margin: 4px 6px; }
QToolTip { background: #12151a; color: #e0e2e5; border: 1px solid #2a2f37; padding: 3px; }
QPushButton { background: #181c22; color: #e0e2e5; border: 1px solid #2a2f37; border-radius: 3px; padding: 4px 12px; }
QPushButton:hover { color: #7dd3fc; border-color: #7dd3fc; }
QPushButton:pressed { background: #222830; }
QPushButton:disabled { color: #555b63; border-color: #22262c; }
)";

// Vector icons on a 20 x 20 grid, so they stay sharp at any scale factor and
// the application needs no icon theme.
void draw_glyph(QPainter& p, Glyph g) {
    auto arrow = [&](QPointF tip, QPointF a, QPointF b) {
        p.drawLine(tip, a);
        p.drawLine(tip, b);
    };
    auto magnifier = [&] {
        p.drawEllipse(QPointF(8.5, 8.5), 5.5, 5.5);
        p.drawLine(QPointF(12.6, 12.6), QPointF(17, 17));
        p.drawLine(QPointF(6, 8.5), QPointF(11, 8.5));
    };
    switch (g) {
        case Glyph::Open: {
            QPainterPath f;
            f.moveTo(2.5, 16);
            f.lineTo(2.5, 4.5);
            f.lineTo(7.5, 4.5);
            f.lineTo(9.5, 6.5);
            f.lineTo(16, 6.5);
            f.lineTo(16, 9);
            f.moveTo(2.5, 16);
            f.lineTo(5, 9);
            f.lineTo(18.5, 9);
            f.lineTo(16, 16);
            f.closeSubpath();
            p.drawPath(f);
            break;
        }
        case Glyph::Export:
            p.drawLine(QPointF(10, 3), QPointF(10, 12));
            arrow({10, 12.5}, {6.5, 9}, {13.5, 9});
            p.drawPolyline(QPolygonF({{3, 12}, {3, 17}, {17, 17}, {17, 12}}));
            break;
        case Glyph::Previous: arrow({7, 10}, {12.5, 4.5}, {12.5, 15.5}); break;
        case Glyph::Next:     arrow({13, 10}, {7.5, 4.5}, {7.5, 15.5}); break;
        case Glyph::Fit:
            p.drawPolyline(QPolygonF({{3, 7}, {3, 3}, {7, 3}}));
            p.drawPolyline(QPolygonF({{13, 3}, {17, 3}, {17, 7}}));
            p.drawPolyline(QPolygonF({{17, 13}, {17, 17}, {13, 17}}));
            p.drawPolyline(QPolygonF({{7, 17}, {3, 17}, {3, 13}}));
            p.drawRect(QRectF(6.5, 6.5, 7, 7));
            break;
        case Glyph::ActualSize:
            p.drawPolyline(QPolygonF({{2.5, 7}, {5, 5}, {5, 15}}));
            p.drawPolyline(QPolygonF({{13.5, 7}, {16, 5}, {16, 15}}));
            p.drawPoint(QPointF(9.8, 8));
            p.drawPoint(QPointF(9.8, 13));
            break;
        case Glyph::ZoomIn:
            magnifier();
            p.drawLine(QPointF(8.5, 6), QPointF(8.5, 11));
            break;
        case Glyph::ZoomOut: magnifier(); break;
        case Glyph::RotateLeft:
        case Glyph::RotateRight:
            if (g == Glyph::RotateLeft) {
                p.translate(20, 0);
                p.scale(-1, 1);
            }
            p.drawArc(QRectF(4, 4, 12, 12), 40 * 16, 285 * 16);
            arrow({15.2, 6.6}, {15.6, 2.6}, {11.2, 6.9});
            break;
        case Glyph::Histogram:
            p.drawPolyline(QPolygonF({{3, 3}, {3, 17}, {17.5, 17}}));
            for (const auto& [x, y] : {std::pair{6.5, 12.0}, {10.0, 5.0}, {13.5, 9.0}})
                p.drawLine(QPointF(x, 14), QPointF(x, y));
            break;
        case Glyph::Inspect: {
            p.drawEllipse(QPointF(10, 10), 6, 6);
            p.drawPoint(QPointF(10, 10));
            for (const auto& l : {QLineF(10, 1.5, 10, 6), QLineF(10, 14, 10, 18.5),
                                  QLineF(1.5, 10, 6, 10), QLineF(14, 10, 18.5, 10)})
                p.drawLine(l);
            break;
        }
        case Glyph::Measurements: {
            QPainterPath s;   // a star with a baseline: "star measurements"
            s.moveTo(10, 2);
            s.quadTo(10.6, 7.4, 16, 8);
            s.quadTo(10.6, 8.6, 10, 14);
            s.quadTo(9.4, 8.6, 4, 8);
            s.quadTo(9.4, 7.4, 10, 2);
            p.drawPath(s);
            p.drawLine(QPointF(3, 17.5), QPointF(17, 17.5));
            p.drawLine(QPointF(3, 15.8), QPointF(3, 17.5));
            p.drawLine(QPointF(17, 15.8), QPointF(17, 17.5));
            break;
        }
        case Glyph::Headers:
            p.drawRect(QRectF(3.5, 2.5, 13, 15));
            for (double y : {6.5, 10.0, 13.5}) {
                p.drawLine(QPointF(6.3, y), QPointF(7.6, y));
                p.drawLine(QPointF(10, y), QPointF(13.8, y));
            }
            break;
        case Glyph::Folder:
            p.drawRect(QRectF(2.5, 3.5, 15, 13));
            p.drawLine(QPointF(2.5, 7.5), QPointF(17.5, 7.5));
            p.drawLine(QPointF(2.5, 12), QPointF(17.5, 12));
            p.drawLine(QPointF(8, 3.5), QPointF(8, 16.5));
            break;
        case Glyph::About:
            p.drawEllipse(QPointF(10, 10), 7.5, 7.5);
            p.drawLine(QPointF(10, 9.5), QPointF(10, 14));
            p.drawPoint(QPointF(10, 6.3));
            break;
    }
}

class GlyphEngine : public QIconEngine {
public:
    explicit GlyphEngine(Glyph g) : g_(g) {}

    void paint(QPainter* p, const QRect& r, QIcon::Mode mode, QIcon::State state) override {
        const QColor c = mode == QIcon::Disabled                       ? kDisabled
                       : state == QIcon::On || mode == QIcon::Active   ? kAccent
                                                                       : kText;
        p->save();
        p->setRenderHint(QPainter::Antialiasing);
        const double s = std::min(r.width(), r.height()) / 20.0;
        p->translate(QRectF(r).center());
        p->scale(s, s);
        p->translate(-10, -10);
        p->setPen(QPen(c, 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        draw_glyph(*p, g_);
        p->restore();
    }

    QPixmap pixmap(const QSize& size, QIcon::Mode mode, QIcon::State state) override {
        QPixmap pm(size);
        pm.fill(Qt::transparent);
        QPainter p(&pm);
        paint(&p, QRect(QPoint(0, 0), size), mode, state);
        return pm;
    }

    QIconEngine* clone() const override { return new GlyphEngine(g_); }

private:
    Glyph g_;
};

}  // namespace

void apply(QApplication& app) {
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
    app.styleHints()->setColorScheme(Qt::ColorScheme::Dark);   // window frames too
#endif
    app.setStyle(QStyleFactory::create(QStringLiteral("Fusion")));

    QPalette p;
    p.setColor(QPalette::Window, kWindow);
    p.setColor(QPalette::WindowText, kText);
    p.setColor(QPalette::Base, kWindow);
    p.setColor(QPalette::AlternateBase, QColor(0x0f, 0x12, 0x16));
    p.setColor(QPalette::Text, kText);
    p.setColor(QPalette::Button, QColor(0x18, 0x1c, 0x22));
    p.setColor(QPalette::ButtonText, kText);
    p.setColor(QPalette::BrightText, Qt::white);
    p.setColor(QPalette::Highlight, QColor(0x1d, 0x3a, 0x4a));
    p.setColor(QPalette::HighlightedText, Qt::white);
    p.setColor(QPalette::Link, kAccent);
    p.setColor(QPalette::LinkVisited, kAccent);
    p.setColor(QPalette::ToolTipBase, QColor(0x12, 0x15, 0x1a));
    p.setColor(QPalette::ToolTipText, kText);
    p.setColor(QPalette::PlaceholderText, kMuted);
    for (auto role : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText})
        p.setColor(QPalette::Disabled, role, kDisabled);
    app.setPalette(p);
    app.setStyleSheet(QString::fromLatin1(kStyleSheet));
}

QColor quality_color(float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    const float good[3] = {0.30f, 0.85f, 0.40f};
    const float fair[3] = {0.98f, 0.78f, 0.20f};
    const float bad[3]  = {0.95f, 0.30f, 0.25f};
    const float* a = t < 0.5f ? good : fair;
    const float* b = t < 0.5f ? fair : bad;
    const float u = t < 0.5f ? t * 2.0f : t * 2.0f - 1.0f;
    return QColor::fromRgbF(a[0] + u * (b[0] - a[0]), a[1] + u * (b[1] - a[1]),
                            a[2] + u * (b[2] - a[2]));
}

QIcon icon(Glyph g) { return QIcon(new GlyphEngine(g)); }

}  // namespace nux::theme
