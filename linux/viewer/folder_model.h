#pragma once

#include "file_info.h"

#include <QAbstractTableModel>
#include <QDateTime>
#include <QFileSystemWatcher>
#include <QHash>
#include <QSortFilterProxyModel>
#include <QThreadPool>
#include <QTimer>

#include <atomic>
#include <memory>
#include <mutex>
#include <vector>

namespace nux {

// The frames of one folder with their headers and measurements.
//
// Listing, reading headers and measuring all happen on background threads;
// results are collected and shown ten times a second. The folder is watched, so
// frames appear while they are being captured.
class FolderModel : public QAbstractTableModel {
    Q_OBJECT
public:
    enum Roles { SortRole = Qt::UserRole, PathRole };

    explicit FolderModel(QObject* parent = nullptr);
    ~FolderModel() override;

    void set_folder(const QString& folder);      // empty: forget everything
    [[nodiscard]] const QString& folder() const { return folder_; }

    void measure(const QStringList& paths);      // those not measured yet
    void measure_all();
    void stop_measuring();
    // A frame measured by the main window.
    void set_result(const QString& path, const fitsx::AnalysisResult& r);

    [[nodiscard]] int row_of(const QString& path) const { return index_.value(path, -1); }
    [[nodiscard]] int measured_count() const;
    [[nodiscard]] int to_measure() const;        // readable frames not measured yet
    [[nodiscard]] bool listing() const { return listing_; }
    [[nodiscard]] int measuring_done() const { return measure_done_; }
    [[nodiscard]] int measuring_total() const { return measure_total_; }

    int rowCount(const QModelIndex& parent = {}) const override;
    int columnCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& i, int role) const override;
    QVariant headerData(int section, Qt::Orientation o, int role) const override;

Q_SIGNALS:
    void status_changed();
    void rows_changing(bool started);   // around insertions and removals

private:
    struct Row {
        QString path, name;
        qint64 size = 0;
        QDateTime modified;
        FileInfo info;
        bool known = false;          // headers read, or tried
        bool measure_failed = false;
    };
    struct Listed {
        QString path, name;
        qint64 size;
        QDateTime modified;
    };
    struct Update {
        int generation;
        QString path;
        qint64 size;                 // of the file the result is about
        bool is_measure;
        FileInfo info;
        fitsx::AnalysisResult analysis;
    };

    void rescan();
    void apply_listing(int generation, const std::vector<Listed>& files);
    void read_later(const Row& row);
    void deliver(Update u);          // any thread
    void flush();
    void row_changed(int row);
    static void fill_file_columns(Row& r);

    QString folder_;
    std::vector<Row> rows_;
    QHash<QString, int> index_;

    std::shared_ptr<std::atomic<int>> generation_ = std::make_shared<std::atomic<int>>(0);
    std::shared_ptr<std::atomic<int>> measure_generation_ = std::make_shared<std::atomic<int>>(0);
    QThreadPool readers_, measurers_;

    std::mutex updates_mutex_;
    std::vector<Update> updates_;
    QTimer flush_timer_;

    QFileSystemWatcher watcher_;
    QTimer rescan_timer_;
    bool listing_ = false;
    int pending_reads_ = 0;
    int measure_total_ = 0, measure_done_ = 0;
};

// Sorts by value, keeping empty cells last in both directions.
class FolderSortProxy : public QSortFilterProxyModel {
    Q_OBJECT
public:
    explicit FolderSortProxy(QObject* parent = nullptr);

protected:
    bool lessThan(const QModelIndex& a, const QModelIndex& b) const override;
};

}  // namespace nux
