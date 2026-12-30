#pragma once

#include "fits_core/analysis.h"
#include "fits_core/fits_image.h"

#include <QTableWidget>

#include <vector>

namespace nux {

// Two-column table: name, value. Ctrl+C copies the selected lines, or all of
// them, tab-separated.
class PairTable : public QTableWidget {
    Q_OBJECT
public:
    PairTable(const QString& name_title, const QString& value_title, QWidget* parent);

    void set_rows(const std::vector<std::pair<QString, QString>>& rows, const QStringList& tooltips = {});
    [[nodiscard]] QString as_text(bool selection_only) const;
    [[nodiscard]] int full_height() const;    // to show every row without scrolling

protected:
    void keyPressEvent(QKeyEvent*) override;
};

// Right-hand column: measurements above, headers below.
class SidePanel : public QWidget {
    Q_OBJECT
public:
    explicit SidePanel(QWidget* parent);

    void set_headers(const std::vector<fitsx::FitsHeader>& headers);
    void set_analysis(const fitsx::AnalysisResult& r);
    void set_analysis_pending();
    void clear();

    void show_measurements(bool on);
    void show_headers(bool on);
    [[nodiscard]] QString measurements_text() const { return measurements_->as_text(false); }
    [[nodiscard]] bool has_measurements() const { return measurements_->rowCount() > 1; }

protected:
    void resizeEvent(QResizeEvent*) override;

private:
    void arrange();

    PairTable* measurements_;
    PairTable* headers_;
};

}  // namespace nux
