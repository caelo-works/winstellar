#include "side_panel.h"

#include <QApplication>
#include <QClipboard>
#include <QHeaderView>
#include <QKeyEvent>
#include <QVBoxLayout>

#include <cmath>

namespace nux {
namespace {

QString fixed(double v, int decimals) {
    return std::isfinite(v) ? QString::number(v, 'f', decimals) : QStringLiteral("-");
}

QString with_count(double v, uint64_t count) {
    if (!std::isfinite(v)) return QStringLiteral("-");
    return QStringLiteral("%1 (%2x)").arg(QString::number(v, 'g', 6), QString::number(count));
}

}  // namespace

PairTable::PairTable(const QString& name_title, const QString& value_title, QWidget* parent)
    : QTableWidget(0, 2, parent) {
    setHorizontalHeaderLabels({name_title, value_title});
    verticalHeader()->hide();
    verticalHeader()->setDefaultSectionSize(fontMetrics().height() + 7);
    horizontalHeader()->setStretchLastSection(true);
    horizontalHeader()->setHighlightSections(false);
    horizontalHeader()->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    setColumnWidth(0, 116);
    setShowGrid(false);
    setAlternatingRowColors(true);
    setSelectionBehavior(QAbstractItemView::SelectRows);
    setEditTriggers(QAbstractItemView::NoEditTriggers);
    setWordWrap(false);
    setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
}

void PairTable::set_rows(const std::vector<std::pair<QString, QString>>& rows, const QStringList& tooltips) {
    setRowCount(static_cast<int>(rows.size()));
    for (int i = 0; i < rowCount(); ++i) {
        const auto& [name, value] = rows[static_cast<size_t>(i)];
        auto* a = new QTableWidgetItem(name);
        auto* b = new QTableWidgetItem(value);
        if (i < tooltips.size() && !tooltips[i].isEmpty()) {
            a->setToolTip(tooltips[i]);
            b->setToolTip(tooltips[i]);
        } else {
            b->setToolTip(value);
        }
        setItem(i, 0, a);
        setItem(i, 1, b);
    }
}

QString PairTable::as_text(bool selection_only) const {
    QString text;
    for (int i = 0; i < rowCount(); ++i)
        if (!selection_only || selectionModel()->isRowSelected(i))
            text += item(i, 0)->text() + QLatin1Char('\t') + item(i, 1)->text() + QLatin1Char('\n');
    return text;
}

int PairTable::full_height() const {
    return horizontalHeader()->sizeHint().height() + verticalHeader()->length() + 2 * frameWidth() + 2;
}

void PairTable::keyPressEvent(QKeyEvent* e) {
    if (e->matches(QKeySequence::Copy)) {
        QApplication::clipboard()->setText(as_text(selectionModel()->hasSelection()));
        return;
    }
    QTableWidget::keyPressEvent(e);
}

SidePanel::SidePanel(QWidget* parent)
    : QWidget(parent),
      measurements_(new PairTable(tr("Metric"), tr("Value"), this)),
      headers_(new PairTable(tr("Keyword"), tr("Value"), this)) {
    setMinimumWidth(200);
    auto* box = new QVBoxLayout(this);
    box->setContentsMargins(0, 0, 0, 0);
    box->setSpacing(1);
    box->addWidget(measurements_);
    box->addWidget(headers_, 1);
}

void SidePanel::set_headers(const std::vector<fitsx::FitsHeader>& headers) {
    std::vector<std::pair<QString, QString>> rows;
    QStringList tips;
    rows.reserve(headers.size());
    for (const auto& h : headers) {
        // COMMENT and HISTORY cards have no value, only text.
        rows.emplace_back(QString::fromUtf8(h.key), QString::fromUtf8(h.value.empty() ? h.comment : h.value));
        tips << (h.comment.empty() ? QString()
                                   : QString::fromUtf8(h.value) + QLatin1Char('\n') + QString::fromUtf8(h.comment));
    }
    headers_->set_rows(rows, tips);
}

void SidePanel::set_analysis(const fitsx::AnalysisResult& r) {
    if (!r.success) {
        measurements_->set_rows({{tr("Status"), tr("analysis failed")}});
        arrange();
        return;
    }
    std::vector<std::pair<QString, QString>> rows;
    if (r.star_count > 0) {
        rows = {{tr("Stars"), QString::number(r.star_count)},
                {tr("HFR (px)"), fixed(r.hfr_median, 2)},
                {tr("HFR SD"), fixed(r.hfr_stddev, 2)},
                {tr("FWHM (px)"), fixed(r.fwhm_median, 2)},
                {tr("Eccentricity"), fixed(r.eccentricity_median, 2)}};
    } else {
        rows = {{tr("Stars"), tr("0 (no detection)")}};
    }
    const std::pair<QString, QString> pixels[] = {{tr("Pixel mean"), fixed(r.mean, 0)},
                                                  {tr("Pixel SD"), fixed(r.stddev, 0)},
                                                  {tr("Pixel median"), fixed(r.median, 0)},
                                                  {tr("Pixel MAD"), fixed(r.mad, 0)},
                                                  {tr("Min"), with_count(r.min_value, r.min_count)},
                                                  {tr("Max"), with_count(r.max_value, r.max_count)}};
    rows.insert(rows.end(), std::begin(pixels), std::end(pixels));
    measurements_->set_rows(rows);
    arrange();
}

void SidePanel::set_analysis_pending() {
    measurements_->set_rows({{tr("Status"), tr("measuring…")}});
    // The height is left alone: browsing would otherwise make the panel jump.
}

void SidePanel::clear() {
    measurements_->set_rows({});
    headers_->set_rows({});
}

void SidePanel::show_measurements(bool on) {
    measurements_->setVisible(on);
    arrange();
}

void SidePanel::show_headers(bool on) {
    headers_->setVisible(on);
    arrange();
}

void SidePanel::resizeEvent(QResizeEvent* e) {
    QWidget::resizeEvent(e);
    arrange();
}

void SidePanel::arrange() {
    // The measurements take the height of their rows, at most half the panel;
    // alone, they take it all.
    if (headers_->isHidden()) {
        measurements_->setMinimumHeight(0);
        measurements_->setMaximumHeight(QWIDGETSIZE_MAX);
    } else {
        measurements_->setFixedHeight(std::min(measurements_->full_height(), height() / 2));
    }
}

}  // namespace nux
