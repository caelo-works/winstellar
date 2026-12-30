#include "folder_panel.h"

#include "theme.h"

#include <QApplication>
#include <QClipboard>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QKeyEvent>
#include <QLabel>
#include <QMenu>
#include <QPushButton>
#include <QSettings>
#include <QTableView>
#include <QVBoxLayout>

#include <algorithm>

namespace nux {
namespace {

// Columns may be added later: a layout saved with another set is ignored.
QString header_key() { return QStringLiteral("folder/columns_%1").arg(kColumnCount); }

}  // namespace

FolderPanel::FolderPanel(QWidget* parent)
    : QWidget(parent), model_(new FolderModel(this)), proxy_(new FolderSortProxy(this)),
      table_(new QTableView(this)), title_(new QLabel(this)), status_(new QLabel(this)),
      measure_(new QPushButton(this)) {
    setMinimumHeight(110);
    proxy_->setSourceModel(model_);

    table_->setModel(proxy_);
    table_->setSortingEnabled(true);
    table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    table_->setSelectionMode(QAbstractItemView::ExtendedSelection);
    table_->setAlternatingRowColors(true);
    table_->setShowGrid(false);
    table_->setWordWrap(false);
    table_->setTextElideMode(Qt::ElideMiddle);   // frame names differ at the end
    table_->setTabKeyNavigation(false);
    table_->setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
    table_->verticalHeader()->hide();
    table_->verticalHeader()->setDefaultSectionSize(fontMetrics().height() + 7);
    table_->installEventFilter(this);

    QHeaderView* header = table_->horizontalHeader();
    header->setHighlightSections(false);
    header->setSectionsMovable(true);
    header->setContextMenuPolicy(Qt::CustomContextMenu);
    if (!header->restoreState(QSettings().value(header_key()).toByteArray())) {
        for (int c = 0; c < kColumnCount; ++c) {
            table_->setColumnHidden(c, !column_spec(static_cast<Column>(c)).shown);
            const QString title = model_->headerData(c, Qt::Horizontal, Qt::DisplayRole).toString();
            table_->setColumnWidth(c, std::max(74, fontMetrics().horizontalAdvance(title) + 34));
        }
        table_->setColumnWidth(static_cast<int>(Column::Name), 300);
        table_->setColumnWidth(static_cast<int>(Column::Object), 120);
        table_->setColumnWidth(static_cast<int>(Column::DateObs), 160);
        table_->sortByColumn(static_cast<int>(Column::Name), Qt::AscendingOrder);
    }

    status_->setStyleSheet(QStringLiteral("color: #8b93a0;"));
    title_->setMinimumWidth(40);
    auto* bar = new QHBoxLayout;
    bar->setContentsMargins(10, 4, 8, 4);
    bar->addWidget(title_, 1);
    bar->addWidget(status_);
    bar->addSpacing(8);
    bar->addWidget(measure_);
    auto* box = new QVBoxLayout(this);
    box->setContentsMargins(0, 0, 0, 0);
    box->setSpacing(0);
    box->addLayout(bar);
    box->addWidget(table_, 1);

    connect(model_, &FolderModel::rows_changing, this, [this](bool started) {
        quiet_ = started;
        if (!started) select_current();
    });
    connect(model_, &FolderModel::status_changed, this, &FolderPanel::update_status);
    connect(measure_, &QPushButton::clicked, this, [this] {
        if (model_->measuring_total() > 0) model_->stop_measuring();
        else model_->measure_all();
    });
    connect(table_->selectionModel(), &QItemSelectionModel::currentRowChanged, this,
            [this](const QModelIndex& now) {
                if (quiet_ || !now.isValid()) return;
                const QString path = now.data(FolderModel::PathRole).toString();
                if (path != current_) Q_EMIT open_requested(path);
            });
    connect(header, &QHeaderView::customContextMenuRequested, this, &FolderPanel::show_columns_menu);
    table_->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(table_, &QWidget::customContextMenuRequested, this, &FolderPanel::show_row_menu);
    update_status();
}

FolderPanel::~FolderPanel() { QSettings().setValue(header_key(), table_->horizontalHeader()->saveState()); }

void FolderPanel::set_folder(const QString& folder) { model_->set_folder(folder); }

void FolderPanel::set_current(const QString& path) {
    current_ = path;   // its row may not exist yet: see rows_changing
    select_current();
}

void FolderPanel::select_current() {
    const int row = model_->row_of(current_);
    if (row < 0) return;
    const QModelIndex i = proxy_->mapFromSource(model_->index(row, 0));
    if (table_->currentIndex().row() == i.row() && table_->selectionModel()->isRowSelected(i.row())) return;
    const bool before = std::exchange(quiet_, true);
    // Keeps the column, so that the table does not scroll back sideways.
    table_->setCurrentIndex(i.siblingAtColumn(std::max(0, table_->currentIndex().column())));
    table_->selectRow(i.row());
    quiet_ = before;
    // Once the table has laid out rows that were only just added.
    QMetaObject::invokeMethod(this, [this] { table_->scrollTo(table_->currentIndex()); }, Qt::QueuedConnection);
}

QStringList FolderPanel::displayed_paths() const {
    QStringList out;
    out.reserve(proxy_->rowCount());
    for (int r = 0; r < proxy_->rowCount(); ++r)
        out << proxy_->index(r, 0).data(FolderModel::PathRole).toString();
    return out;
}

QStringList FolderPanel::selected_paths() const {
    auto rows = table_->selectionModel()->selectedRows();
    std::sort(rows.begin(), rows.end(), [](const auto& a, const auto& b) { return a.row() < b.row(); });
    QStringList out;
    for (const QModelIndex& i : std::as_const(rows)) out << i.data(FolderModel::PathRole).toString();
    return out;
}

void FolderPanel::update_status() {
    title_->setText(fontMetrics().elidedText(model_->folder(), Qt::ElideMiddle, title_->width()));
    title_->setToolTip(model_->folder());
    const bool measuring = model_->measuring_total() > 0;
    if (model_->folder().isEmpty()) status_->clear();
    else if (measuring)
        status_->setText(tr("Measuring %1 of %2…").arg(model_->measuring_done() + 1).arg(model_->measuring_total()));
    else if (model_->listing() && model_->rowCount() == 0) status_->setText(tr("Reading the folder…"));
    else status_->setText(tr("%1 frames, %2 measured").arg(model_->rowCount()).arg(model_->measured_count()));
    measure_->setText(measuring ? tr("Stop") : tr("Measure all"));
    measure_->setToolTip(measuring ? QString()
                                   : tr("Measure stars and background in every frame not measured yet"));
    measure_->setEnabled(measuring || model_->to_measure() > 0);
}

void FolderPanel::resizeEvent(QResizeEvent* e) {
    QWidget::resizeEvent(e);
    update_status();
}

void FolderPanel::show_columns_menu(const QPoint& pos) {
    QMenu menu(this);
    for (int c = 1; c < kColumnCount; ++c) {   // the name always stays
        QAction* a = menu.addAction(model_->headerData(c, Qt::Horizontal, Qt::DisplayRole).toString());
        a->setCheckable(true);
        a->setChecked(!table_->isColumnHidden(c));
        connect(a, &QAction::toggled, this, [this, c](bool on) { table_->setColumnHidden(c, !on); });
    }
    menu.exec(table_->horizontalHeader()->mapToGlobal(pos));
}

void FolderPanel::show_row_menu(const QPoint& pos) {
    const QStringList paths = selected_paths();
    if (paths.isEmpty()) return;
    QMenu menu(this);
    connect(menu.addAction(tr("Measure")), &QAction::triggered, this, [&] { model_->measure(paths); });
    connect(menu.addAction(tr("Copy rows")), &QAction::triggered, this, &FolderPanel::copy_rows);
    menu.addSeparator();
    connect(menu.addAction(tr("Open file location")), &QAction::triggered, this,
            [&] { Q_EMIT reveal_requested(paths.first()); });
    menu.exec(table_->viewport()->mapToGlobal(pos));
}

void FolderPanel::copy_rows() const {
    const QHeaderView* header = table_->horizontalHeader();
    QList<int> columns;   // as arranged on screen
    for (int v = 0; v < header->count(); ++v)
        if (const int c = header->logicalIndex(v); !header->isSectionHidden(c)) columns << c;

    QStringList lines, cells;
    for (int c : std::as_const(columns)) cells << proxy_->headerData(c, Qt::Horizontal).toString();
    lines << cells.join(QLatin1Char('\t'));
    auto rows = table_->selectionModel()->selectedRows();
    std::sort(rows.begin(), rows.end(), [](const auto& a, const auto& b) { return a.row() < b.row(); });
    for (const QModelIndex& i : std::as_const(rows)) {
        cells.clear();
        for (int c : std::as_const(columns)) cells << i.siblingAtColumn(c).data().toString();
        lines << cells.join(QLatin1Char('\t'));
    }
    QApplication::clipboard()->setText(lines.join(QLatin1Char('\n')) + QLatin1Char('\n'));
}

bool FolderPanel::eventFilter(QObject* watched, QEvent* e) {
    if (watched == table_ && e->type() == QEvent::KeyPress && static_cast<QKeyEvent*>(e)->matches(QKeySequence::Copy)) {
        copy_rows();
        return true;
    }
    return QWidget::eventFilter(watched, e);
}

}  // namespace nux
