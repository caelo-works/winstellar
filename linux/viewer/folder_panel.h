#pragma once

#include "folder_model.h"

#include <QWidget>

class QLabel;
class QPushButton;
class QTableView;

namespace nux {

// Sortable table of the frames of a folder: the counterpart of WinStellar's
// Explorer columns, on every desktop.
class FolderPanel : public QWidget {
    Q_OBJECT
public:
    explicit FolderPanel(QWidget* parent);
    ~FolderPanel() override;

    [[nodiscard]] FolderModel& model() { return *model_; }
    [[nodiscard]] QTableView& table() { return *table_; }

    void set_folder(const QString& folder);
    void set_current(const QString& path);          // highlights without opening
    [[nodiscard]] QStringList displayed_paths() const;   // in table order

Q_SIGNALS:
    void open_requested(const QString& path);
    void reveal_requested(const QString& path);

protected:
    bool eventFilter(QObject* watched, QEvent* e) override;
    void resizeEvent(QResizeEvent*) override;

private:
    void update_status();
    void show_columns_menu(const QPoint& pos);
    void show_row_menu(const QPoint& pos);
    void copy_rows() const;
    void select_current();
    [[nodiscard]] QStringList selected_paths() const;

    FolderModel* model_;
    FolderSortProxy* proxy_;
    QTableView* table_;
    QLabel *title_, *status_;
    QPushButton* measure_;
    QString current_;       // open in the viewer
    bool quiet_ = false;    // the selection is moving, but not by the user
};

}  // namespace nux
