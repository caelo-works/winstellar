#pragma once

#include <QWidget>

namespace nux {

// A small window that stays above the main one. Closing it only hides it, and
// it reopens at the size it had (its position too, where the desktop lets
// applications choose one: Wayland does not).
class ToolWindow : public QWidget {
    Q_OBJECT
public:
    ToolWindow(const QString& title, const QString& settings_key, QSize size, QWidget* parent);

Q_SIGNALS:
    void visibility_changed(bool visible);

protected:
    void showEvent(QShowEvent*) override;
    void hideEvent(QHideEvent*) override;

private:
    QString key_;
    bool restored_ = false;
};

}  // namespace nux
