#pragma once

#include "exporter.h"
#include "fits_core/analysis.h"
#include "fits_core/fits_image.h"
#include "frame.h"
#include "job_runner.h"

#include <QMainWindow>

#include <cstdint>
#include <functional>
#include <memory>

class QAction;
class QSplitter;
class QToolButton;

namespace nux {

class AberrationWindow;
class BackgroundWindow;
class FolderPanel;
class HistogramWindow;
class ImageView;
class SidePanel;
class TiltWindow;

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    MainWindow();
    ~MainWindow() override;

    void open(const QString& path);        // a file or a folder

    [[nodiscard]] const QString& current_path() const { return path_; }
    // The file asked for is on screen (or was refused) and measured.
    [[nodiscard]] bool is_idle() const { return !loading_ && (analysed_ || !image_); }
    [[nodiscard]] ImageView& view() { return *view_; }
    [[nodiscard]] FolderPanel& folder_panel() { return *folder_; }
    [[nodiscard]] QAction* action(const char* name) const;

protected:
    void closeEvent(QCloseEvent*) override;
    void dragEnterEvent(QDragEnterEvent*) override;
    void dropEvent(QDropEvent*) override;
    void contextMenuEvent(QContextMenuEvent*) override;

private:
    enum class StretchMode { Auto, None, Custom };

    struct Loaded {
        QString error;
        std::shared_ptr<const fitsx::FitsImage> image;
        std::shared_ptr<const RenderedFrame> frame;
        fitsx::StretchParams stretch;
    };

    void build_actions();
    void build_toolbar();
    void build_windows();

    void open_dialog();
    void open_folder_dialog();
    void open_folder(const QString& folder);
    void step(int direction);
    void load(const QString& path);
    void on_loaded(const Loaded& r);
    void on_analysed(const fitsx::AnalysisResult& r, std::shared_ptr<const fitsx::DetailedAnalysis> detail);
    void request_analysis();

    void set_stretch_mode(StretchMode mode);
    [[nodiscard]] fitsx::StretchParams stretch_for(StretchMode mode) const;
    void set_custom_stretch(const fitsx::StretchParams& p);
    void render();
    void refresh_stretch_actions();

    // Inspection: each part works only while it is shown.
    void refresh_inspection();
    void request_detail_if_needed();
    void request_plate();
    void refresh_background();

    void export_as(ExportFormat f);
    void on_exported(const ExportOutcome& out, const QString& destination);
    void copy_measurements();
    void reveal(const QString& path);
    void sync_folder_panel();
    void update_title();
    void update_enabled();

    using Image = std::shared_ptr<const fitsx::FitsImage>;
    // Run `then` in this window's thread, unless another image has replaced
    // this one by then.
    void deliver_for(const Image& image, std::function<void()> then);

    ImageView* view_;
    SidePanel* side_;
    FolderPanel* folder_;
    QSplitter *columns_, *rows_;
    HistogramWindow* histogram_ = nullptr;
    TiltWindow* tilt_ = nullptr;
    AberrationWindow* aberration_ = nullptr;
    BackgroundWindow* background_ = nullptr;
    QToolButton* export_button_ = nullptr;

    QAction *open_, *open_folder_, *previous_, *next_, *fit_, *actual_, *zoom_out_, *zoom_in_,
        *rotate_left_, *rotate_right_, *stretch_none_, *stretch_auto_, *show_histogram_, *show_measurements_,
        *show_headers_, *show_folder_, *about_, *show_stars_, *show_tilt_, *show_aberration_,
        *show_background_, *copy_, *reveal_;

    QString path_;               // what was asked for last, loaded or not
    // While another file loads, everything below still describes the picture on
    // screen, so nothing may assume that it came from path_.
    Image image_;
    QString image_path_;
    std::shared_ptr<const RenderedFrame> frame_;
    std::shared_ptr<const fitsx::DetailedAnalysis> detail_;
    fitsx::StretchParams stretch_;
    StretchMode mode_ = StretchMode::Auto;
    bool loading_ = false;
    bool analysed_ = false, detail_requested_ = false, background_requested_ = false;

    std::uint64_t load_generation_ = 0;   // counts load requests
    int exports_running_ = 0;
    QString export_status_;
    bool closing_ = false;

    // Last members: their threads stop first, while everything else exists.
    enum LoadSlot { kLoad, kRender, kLoadSlots };
    enum InspectSlot { kAnalysis, kDetail, kPlate, kBackground, kInspectSlots };
    QueuedJobRunner exporter_;
    LatestJobRunner inspector_{kInspectSlots};
    LatestJobRunner loader_{kLoadSlots};
};

}  // namespace nux
