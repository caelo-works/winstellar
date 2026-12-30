#include "tool_window.h"

#include <QHideEvent>
#include <QSettings>
#include <QShowEvent>

namespace nux {

ToolWindow::ToolWindow(const QString& title, const QString& settings_key, QSize size, QWidget* parent)
    : QWidget(parent, Qt::Tool), key_(QStringLiteral("windows/") + settings_key) {
    setWindowTitle(title);
    resize(size);
}

void ToolWindow::showEvent(QShowEvent* e) {
    if (!restored_) {
        restored_ = true;
        restoreGeometry(QSettings().value(key_).toByteArray());
    }
    QWidget::showEvent(e);
    if (!e->spontaneous()) Q_EMIT visibility_changed(true);
}

void ToolWindow::hideEvent(QHideEvent* e) {
    QWidget::hideEvent(e);
    if (e->spontaneous()) return;   // minimised with the main window
    QSettings().setValue(key_, saveGeometry());
    Q_EMIT visibility_changed(false);
}

}  // namespace nux
