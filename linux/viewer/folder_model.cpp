#include "folder_model.h"

#include "theme.h"

#include <QCoreApplication>
#include <QDir>
#include <QLocale>
#include <QSize>

#include <algorithm>
#include <thread>

namespace nux {
namespace {

constexpr int kReaders = 4;              // small reads, mostly waiting for the disk or network
constexpr int kFlushMs = 100;
constexpr int kRescanMs = 700;
constexpr int kStillWritingSecs = 60;    // an unreadable frame this young is retried

// Each measurement holds a whole decoded frame, several hundred megabytes for
// a large sensor: a few at a time, not one per core.
int measure_threads() {
    return std::clamp(static_cast<int>(std::thread::hardware_concurrency()) / 2, 1, 3);
}

}  // namespace

FolderModel::FolderModel(QObject* parent) : QAbstractTableModel(parent) {
    readers_.setMaxThreadCount(kReaders);
    measurers_.setMaxThreadCount(measure_threads());
    measurers_.setThreadPriority(QThread::LowPriority);   // browsing stays smooth
    flush_timer_.setInterval(kFlushMs);
    connect(&flush_timer_, &QTimer::timeout, this, &FolderModel::flush);
    rescan_timer_.setSingleShot(true);
    rescan_timer_.setInterval(kRescanMs);
    connect(&rescan_timer_, &QTimer::timeout, this, &FolderModel::rescan);
    connect(&watcher_, &QFileSystemWatcher::directoryChanged, this, [this] {
        // Not restarted on every event: a busy folder must still be refreshed.
        if (!rescan_timer_.isActive()) rescan_timer_.start();
    });
}

FolderModel::~FolderModel() {
    ++*generation_;
    ++*measure_generation_;
    readers_.clear();
    measurers_.clear();
    readers_.waitForDone();
    measurers_.waitForDone();
}

void FolderModel::set_folder(const QString& folder) {
    const QString clean = folder.isEmpty() ? QString() : QDir(folder).absolutePath();
    if (clean == folder_) return;
    ++*generation_;
    stop_measuring();
    readers_.clear();
    rescan_timer_.stop();
    if (!watcher_.directories().isEmpty()) watcher_.removePaths(watcher_.directories());

    Q_EMIT rows_changing(true);
    beginResetModel();
    folder_ = clean;
    rows_.clear();
    index_.clear();
    pending_reads_ = 0;
    listing_ = false;
    endResetModel();
    Q_EMIT rows_changing(false);

    if (!folder_.isEmpty()) {
        watcher_.addPath(folder_);
        rescan();
    }
    Q_EMIT status_changed();
}

void FolderModel::rescan() {
    if (folder_.isEmpty()) return;
    if (listing_) {
        rescan_timer_.start();
        return;
    }
    listing_ = true;
    const int generation = *generation_;
    readers_.start([this, generation, folder = folder_] {
        std::vector<Listed> files;
        const auto entries = QDir(folder).entryInfoList(image_name_filters(), QDir::Files, QDir::NoSort);
        files.reserve(static_cast<size_t>(entries.size()));
        for (const QFileInfo& e : entries)
            files.push_back({e.absoluteFilePath(), e.fileName(), e.size(), e.lastModified()});
        std::sort(files.begin(), files.end(),
                  [](const Listed& a, const Listed& b) { return natural_less(a.name, b.name); });
        QMetaObject::invokeMethod(this, [this, generation, files = std::move(files)] {
            apply_listing(generation, files);
        });
    }, /*priority=*/1);
}

void FolderModel::apply_listing(int generation, const std::vector<Listed>& files) {
    if (generation != *generation_) return;
    listing_ = false;

    QHash<QString, int> present;
    present.reserve(static_cast<qsizetype>(files.size()));
    for (size_t i = 0; i < files.size(); ++i) present.insert(files[i].path, static_cast<int>(i));

    Q_EMIT rows_changing(true);
    for (int r = static_cast<int>(rows_.size()) - 1; r >= 0; --r) {
        if (present.contains(rows_[static_cast<size_t>(r)].path)) continue;
        beginRemoveRows({}, r, r);
        rows_.erase(rows_.begin() + r);
        endRemoveRows();
    }
    index_.clear();
    for (size_t r = 0; r < rows_.size(); ++r) index_.insert(rows_[r].path, static_cast<int>(r));

    std::vector<Row> added;
    for (const Listed& f : files) {
        const int r = row_of(f.path);
        if (r < 0) {
            Row row;
            row.path = f.path;
            row.name = f.name;
            row.size = f.size;
            row.modified = f.modified;
            fill_file_columns(row);
            added.push_back(std::move(row));
            continue;
        }
        Row& row = rows_[static_cast<size_t>(r)];
        const bool changed = row.size != f.size || row.modified != f.modified;
        if (!changed && !(row.known && !row.info.readable)) continue;
        row.size = f.size;
        row.modified = f.modified;
        row.measure_failed = false;
        read_later(row);
    }
    if (!added.empty()) {
        const int first = static_cast<int>(rows_.size());
        beginInsertRows({}, first, first + static_cast<int>(added.size()) - 1);
        for (Row& row : added) {
            index_.insert(row.path, static_cast<int>(rows_.size()));
            rows_.push_back(std::move(row));
        }
        endInsertRows();
        for (size_t r = static_cast<size_t>(first); r < rows_.size(); ++r) read_later(rows_[r]);
    }
    Q_EMIT rows_changing(false);
    Q_EMIT status_changed();
}

void FolderModel::read_later(const Row& row) {
    ++pending_reads_;
    flush_timer_.start();
    const int generation = *generation_;
    readers_.start([this, generation, path = row.path, size = row.size, current = generation_] {
        if (generation != *current) return;
        Update u{generation, path, size, false, {}, {}};
        try {
            u.info = read_file_info(path);
        } catch (...) {
            // Shown as unreadable.
        }
        deliver(std::move(u));
    });
}

void FolderModel::measure_all() {
    QStringList paths;
    for (const Row& r : rows_) paths << r.path;
    measure(paths);
}

void FolderModel::measure(const QStringList& paths) {
    const int generation = *measure_generation_;
    for (const QString& path : paths) {
        const int i = row_of(path);
        if (i < 0) continue;
        const Row& row = rows_[static_cast<size_t>(i)];
        if (row.info.measured || (row.known && !row.info.readable)) continue;
        ++measure_total_;
        measurers_.start([this, generation, path, size = row.size, current = measure_generation_] {
            if (generation != *current) return;
            Update u{generation, path, size, true, {}, {}};
            try {
                u.analysis = measure_file(path);
            } catch (...) {
                // Out of memory or a damaged file: shown as not measurable.
            }
            deliver(std::move(u));
        });
    }
    if (measure_total_ > 0) flush_timer_.start();
    Q_EMIT status_changed();
}

void FolderModel::stop_measuring() {
    ++*measure_generation_;
    measurers_.clear();
    measure_total_ = measure_done_ = 0;
    Q_EMIT status_changed();
}

void FolderModel::set_result(const QString& path, const fitsx::AnalysisResult& r) {
    const int i = row_of(path);
    if (i < 0 || !r.success) return;
    Row& row = rows_[static_cast<size_t>(i)];
    row.info.measured = true;
    set_measurements(row.info.values, r);
    row_changed(i);
    Q_EMIT status_changed();
}

void FolderModel::deliver(Update u) {
    std::lock_guard lk(updates_mutex_);
    updates_.push_back(std::move(u));
}

void FolderModel::flush() {
    std::vector<Update> updates;
    {
        std::lock_guard lk(updates_mutex_);
        updates.swap(updates_);
    }
    bool retry = false;
    for (Update& u : updates) {
        if (u.generation != (u.is_measure ? *measure_generation_ : *generation_)) continue;
        if (u.is_measure) ++measure_done_;
        else --pending_reads_;
        const int i = row_of(u.path);
        if (i < 0) continue;
        Row& row = rows_[static_cast<size_t>(i)];
        if (row.size != u.size) continue;   // the file grew meanwhile; it is being read again
        if (u.is_measure) {
            row.info.measured = u.analysis.success;
            row.measure_failed = !u.analysis.success;
            set_measurements(row.info.values, u.analysis);
        } else {
            row.info = std::move(u.info);
            row.known = true;
            fill_file_columns(row);
            retry |= !row.info.readable &&
                     row.modified.secsTo(QDateTime::currentDateTime()) < kStillWritingSecs;
        }
        row_changed(i);
    }
    if (retry && !rescan_timer_.isActive()) rescan_timer_.start(2000);
    if (measure_total_ > 0 && measure_done_ >= measure_total_) measure_total_ = measure_done_ = 0;
    if (pending_reads_ <= 0 && measure_total_ == 0) flush_timer_.stop();
    if (!updates.empty()) Q_EMIT status_changed();
}

void FolderModel::row_changed(int row) {
    Q_EMIT dataChanged(index(row, 0), index(row, kColumnCount - 1));
}

void FolderModel::fill_file_columns(Row& r) {
    r.info.values[static_cast<size_t>(Column::Name)] = r.name;
    r.info.values[static_cast<size_t>(Column::FileSize)] = r.size;
    r.info.values[static_cast<size_t>(Column::Modified)] = r.modified;
}

int FolderModel::measured_count() const {
    return static_cast<int>(std::count_if(rows_.begin(), rows_.end(), [](const Row& r) { return r.info.measured; }));
}

int FolderModel::to_measure() const {
    return static_cast<int>(std::count_if(rows_.begin(), rows_.end(), [](const Row& r) {
        return !r.info.measured && !r.measure_failed && (r.info.readable || !r.known);
    }));
}

int FolderModel::rowCount(const QModelIndex& parent) const {
    return parent.isValid() ? 0 : static_cast<int>(rows_.size());
}

int FolderModel::columnCount(const QModelIndex& parent) const { return parent.isValid() ? 0 : kColumnCount; }

QVariant FolderModel::data(const QModelIndex& i, int role) const {
    if (!i.isValid()) return {};
    const Row& row = rows_[static_cast<size_t>(i.row())];
    const auto column = static_cast<Column>(i.column());
    const QVariant& v = row.info.values[static_cast<size_t>(i.column())];
    const ColumnSpec& spec = column_spec(column);
    switch (role) {
        case PathRole: return row.path;
        case SortRole:
            if (column == Column::Dimensions && v.isValid()) {
                const QSize s = v.toSize();
                return static_cast<qlonglong>(s.width()) * s.height();
            }
            return v;
        case Qt::DisplayRole:
            if (!v.isValid()) return {};
            switch (column) {
                case Column::Dimensions: {
                    const QSize s = v.toSize();
                    return QStringLiteral("%1 × %2").arg(QString::number(s.width()), QString::number(s.height()));
                }
                case Column::FileSize: return QLocale().formattedDataSize(v.toLongLong(), 1);
                case Column::DateObs:  return v.toDateTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"));
                case Column::Modified: return v.toDateTime().toString(QStringLiteral("yyyy-MM-dd HH:mm"));
                case Column::PixelMin:
                case Column::PixelMax: return QString::number(v.toDouble(), 'g', 6);
                default: break;
            }
            return spec.decimals >= 0 ? QString::number(v.toDouble(), 'f', spec.decimals) : v.toString();
        case Qt::TextAlignmentRole:
            return QVariant::fromValue(Qt::Alignment(Qt::AlignVCenter | (spec.numeric ? Qt::AlignRight : Qt::AlignLeft)));
        case Qt::ForegroundRole:
            if ((row.known && !row.info.readable) || row.measure_failed) return theme::kDisabled;
            return {};
        case Qt::ToolTipRole:
            if (row.known && !row.info.readable) return tr("This file cannot be read.");
            if (row.measure_failed) return tr("This frame could not be measured.");
            return column == Column::Name ? QVariant(row.name) : QVariant();
        default: return {};
    }
}

QVariant FolderModel::headerData(int section, Qt::Orientation o, int role) const {
    if (o != Qt::Horizontal || section < 0 || section >= kColumnCount) return {};
    const ColumnSpec& spec = column_spec(static_cast<Column>(section));
    if (role == Qt::DisplayRole) return QCoreApplication::translate("nux::Columns", spec.title);
    if (role == Qt::TextAlignmentRole)
        return QVariant::fromValue(Qt::Alignment(Qt::AlignVCenter | (spec.numeric ? Qt::AlignRight : Qt::AlignLeft)));
    return {};
}

FolderSortProxy::FolderSortProxy(QObject* parent) : QSortFilterProxyModel(parent) {
    setSortRole(FolderModel::SortRole);
    setDynamicSortFilter(true);
}

bool FolderSortProxy::lessThan(const QModelIndex& a, const QModelIndex& b) const {
    const QVariant x = a.data(FolderModel::SortRole), y = b.data(FolderModel::SortRole);
    if (x.isValid() != y.isValid()) return x.isValid() == (sortOrder() == Qt::AscendingOrder);
    if (x.isValid()) {
        const bool text = x.typeId() == QMetaType::QString;
        if (text ? x.toString() != y.toString() : QVariant::compare(x, y) != QPartialOrdering::Equivalent)
            return text ? natural_less(x.toString(), y.toString())
                        : QVariant::compare(x, y) == QPartialOrdering::Less;
    }
    // Equal values: by name, upwards in both directions.
    const auto name = [](const QModelIndex& i) {
        return i.siblingAtColumn(static_cast<int>(Column::Name)).data(FolderModel::SortRole).toString();
    };
    return natural_less(name(a), name(b)) == (sortOrder() == Qt::AscendingOrder) && a != b;
}

}  // namespace nux
