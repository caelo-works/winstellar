#include "main_window.h"

#include "aberration_window.h"
#include "about_dialog.h"
#include "background_window.h"
#include "file_info.h"
#include "fits_core/background.h"
#include "fits_core/cache.h"
#include "fits_core/fits_loader.h"
#include "fits_core/fits_stretch.h"
#include "fits_core/psf.h"
#include "folder_panel.h"
#include "histogram_window.h"
#include "image_view.h"
#include "side_panel.h"
#include "theme.h"
#include "tilt_window.h"

#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QClipboard>
#include <QCloseEvent>
#include <QContextMenuEvent>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDesktopServices>
#include <QDir>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QMenu>
#include <QMessageBox>
#include <QMimeData>
#include <QSettings>
#include <QSplitter>
#include <QToolBar>
#include <QToolButton>
#include <QUrl>

#include <filesystem>

namespace nux {
namespace {

using theme::Glyph;

constexpr double kZoomStep = 1.25;

std::filesystem::path to_path(const QString& s) { return QFile::encodeName(s).toStdString(); }

}  // namespace

MainWindow::MainWindow()
    : view_(new ImageView(this)), side_(new SidePanel(this)), folder_(new FolderPanel(this)),
      columns_(new QSplitter(Qt::Horizontal, this)), rows_(new QSplitter(Qt::Vertical, this)) {
    setAcceptDrops(true);
    setContextMenuPolicy(Qt::DefaultContextMenu);

    rows_->addWidget(view_);
    rows_->addWidget(folder_);
    rows_->setStretchFactor(0, 1);
    columns_->addWidget(rows_);
    columns_->addWidget(side_);
    columns_->setStretchFactor(0, 1);
    for (QSplitter* s : {rows_, columns_}) {
        s->setHandleWidth(3);
        s->setChildrenCollapsible(false);
    }
    setCentralWidget(columns_);

    build_windows();
    build_actions();
    build_toolbar();

    connect(view_, &ImageView::view_changed, this, &MainWindow::update_title);
    connect(folder_, &FolderPanel::open_requested, this, &MainWindow::load);
    connect(folder_, &FolderPanel::reveal_requested, this, &MainWindow::reveal);

    const QSettings s;
    if (!restoreGeometry(s.value(QStringLiteral("window/geometry")).toByteArray())) resize(1200, 800);
    if (!columns_->restoreState(s.value(QStringLiteral("window/columns")).toByteArray()))
        columns_->setSizes({880, 320});
    if (!rows_->restoreState(s.value(QStringLiteral("window/rows")).toByteArray())) rows_->setSizes({520, 240});
    show_measurements_->setChecked(s.value(QStringLiteral("window/measurements"), true).toBool());
    show_headers_->setChecked(s.value(QStringLiteral("window/headers"), true).toBool());
    show_folder_->setChecked(s.value(QStringLiteral("window/folder"), false).toBool());
    folder_->setVisible(show_folder_->isChecked());
    side_->show_measurements(show_measurements_->isChecked());
    side_->show_headers(show_headers_->isChecked());
    side_->setVisible(show_measurements_->isChecked() || show_headers_->isChecked());

    refresh_stretch_actions();
    update_enabled();
    update_title();
    view_->setFocus();
}

MainWindow::~MainWindow() {
    // While this object is whole: hiding them updates the toolbar.
    for (QWidget* w : std::initializer_list<QWidget*>{histogram_, tilt_, aberration_, background_}) w->hide();
}

// ---- Construction ----------------------------------------------------------

void MainWindow::build_windows() {
    histogram_ = new HistogramWindow(this);
    tilt_ = new TiltWindow(this);
    aberration_ = new AberrationWindow(this);
    background_ = new BackgroundWindow(this);

    connect(histogram_, &HistogramWindow::params_edited, this, &MainWindow::set_custom_stretch);
    connect(histogram_, &HistogramWindow::auto_requested, this, [this] { set_stretch_mode(StretchMode::Auto); });
    connect(histogram_, &HistogramWindow::raw_requested, this, [this] { set_stretch_mode(StretchMode::None); });
    connect(aberration_, &AberrationWindow::plate_needed, this, &MainWindow::request_plate);
}

void MainWindow::build_actions() {
    const auto make = [this](const char* name, const QString& text, std::initializer_list<QKeySequence> keys,
                             auto&& run) {
        auto* a = new QAction(text, this);
        a->setObjectName(QLatin1String(name));
        a->setShortcuts(QList<QKeySequence>(keys));
        connect(a, &QAction::triggered, this, run);
        addAction(a);
        return a;
    };
    const auto toggle = [this](const char* name, const QString& text, const QKeySequence& key, auto&& run) {
        auto* a = new QAction(text, this);
        a->setObjectName(QLatin1String(name));
        a->setCheckable(true);
        if (!key.isEmpty()) a->setShortcut(key);
        connect(a, &QAction::toggled, this, run);
        addAction(a);
        return a;
    };

    open_ = make("open", tr("Open…"), {QKeySequence::Open}, [this] { open_dialog(); });
    open_folder_ = make("open_folder", tr("Open folder…"), {Qt::CTRL | Qt::SHIFT | Qt::Key_O},
                        [this] { open_folder_dialog(); });
    previous_ = make("previous", tr("Previous image (← / PgUp)"), {Qt::Key_Left, Qt::Key_PageUp}, [this] { step(-1); });
    next_ = make("next", tr("Next image (→ / PgDn)"), {Qt::Key_Right, Qt::Key_PageDown}, [this] { step(1); });
    fit_ = make("fit", tr("Fit to window (F)"), {Qt::Key_F}, [this] { view_->zoom_to_fit(); });
    actual_ = make("actual", tr("Actual size (1)"), {Qt::Key_1}, [this] { view_->zoom_actual(); });
    zoom_out_ = make("zoom_out", tr("Zoom out (−)"), {Qt::Key_Minus, QKeySequence::ZoomOut},
                     [this] { view_->zoom_by(1 / kZoomStep); });
    zoom_in_ = make("zoom_in", tr("Zoom in (+)"), {Qt::Key_Plus, Qt::Key_Equal, QKeySequence::ZoomIn},
                    [this] { view_->zoom_by(kZoomStep); });
    const auto turn = [this](int degrees) {
        view_->rotate(degrees);
        tilt_->set_rotation(view_->rotation());
        aberration_->set_rotation(view_->rotation());
        background_->set_rotation(view_->rotation());
    };
    rotate_left_ = make("rotate_left", tr("Rotate 90° left (Shift+R)"), {Qt::SHIFT | Qt::Key_R}, [turn] { turn(-90); });
    rotate_right_ = make("rotate_right", tr("Rotate 90° right (R)"), {Qt::Key_R}, [turn] { turn(90); });

    stretch_none_ = make("stretch_none", tr("RAW"), {}, [this] { set_stretch_mode(StretchMode::None); });
    stretch_none_->setToolTip(tr("No stretch (linear, 0..max)"));
    stretch_none_->setCheckable(true);
    stretch_auto_ = make("stretch_auto", tr("Auto"), {}, [this] { set_stretch_mode(StretchMode::Auto); });
    stretch_auto_->setToolTip(tr("Auto stretch (PixInsight AutoSTF)"));
    stretch_auto_->setCheckable(true);

    // The windows can also be closed with their own button: the action follows.
    const auto window = [&](const char* name, const QString& text, const QKeySequence& key, ToolWindow* w) {
        QAction* a = toggle(name, text, key, [this, w](bool on) {
            w->setVisible(on);
            if (on) refresh_inspection();
        });
        connect(w, &ToolWindow::visibility_changed, a, &QAction::setChecked);
        return a;
    };
    show_histogram_ = window("histogram", tr("Histogram and stretch sliders (Ctrl+H)"), Qt::CTRL | Qt::Key_H, histogram_);
    show_tilt_ = window("tilt", tr("Tilt diagram…"), {}, tilt_);
    show_aberration_ = window("aberration", tr("Aberration inspector…"), {}, aberration_);
    show_background_ = window("background", tr("Background map…"), {}, background_);
    show_stars_ = toggle("stars", tr("Star markers"), {}, [this](bool on) {
        view_->set_show_stars(on);
        request_detail_if_needed();
    });

    const auto side = [this] {
        side_->show_measurements(show_measurements_->isChecked());
        side_->show_headers(show_headers_->isChecked());
        side_->setVisible(show_measurements_->isChecked() || show_headers_->isChecked());
    };
    show_measurements_ = toggle("measurements", tr("Show / hide measurements (A)"), Qt::Key_A, side);
    show_headers_ = toggle("headers", tr("Show / hide headers (H)"), Qt::Key_H, side);
    show_folder_ = toggle("folder", tr("Show / hide the folder table (T)"), Qt::Key_T, [this](bool on) {
        folder_->setVisible(on);
        sync_folder_panel();
    });

    about_ = make("about", tr("About NuxStellar and shortcuts"), {}, [this] { AboutDialog(this).exec(); });
    copy_ = make("copy", tr("Copy measurements"), {}, [this] { copy_measurements(); });
    reveal_ = make("reveal", tr("Open file location"), {}, [this] { reveal(path_); });

    const std::pair<QAction*, Glyph> icons[] = {
        {open_, Glyph::Open}, {previous_, Glyph::Previous}, {next_, Glyph::Next}, {fit_, Glyph::Fit},
        {actual_, Glyph::ActualSize}, {zoom_out_, Glyph::ZoomOut}, {zoom_in_, Glyph::ZoomIn},
        {rotate_left_, Glyph::RotateLeft}, {rotate_right_, Glyph::RotateRight},
        {show_histogram_, Glyph::Histogram}, {show_measurements_, Glyph::Measurements},
        {show_headers_, Glyph::Headers}, {show_folder_, Glyph::Folder}, {about_, Glyph::About}};
    for (const auto& [a, g] : icons) a->setIcon(theme::icon(g));
}

void MainWindow::build_toolbar() {
    auto* bar = addToolBar(tr("Tools"));
    bar->setObjectName(QStringLiteral("tools"));
    bar->setMovable(false);
    bar->setContextMenuPolicy(Qt::PreventContextMenu);   // no "hide the toolbar" menu
    bar->setIconSize(QSize(20, 20));

    const auto menu_button = [&](Glyph g, const QString& tip, QMenu* menu) {
        auto* b = new QToolButton(bar);
        b->setIcon(theme::icon(g));
        b->setToolTip(tip);
        b->setMenu(menu);
        b->setPopupMode(QToolButton::InstantPopup);
        b->setFocusPolicy(Qt::NoFocus);
        bar->addWidget(b);
        return b;
    };

    bar->addAction(open_);
    auto* exports = new QMenu(this);
    for (ExportFormat f : {ExportFormat::Jpeg, ExportFormat::Png, ExportFormat::Tiff, ExportFormat::Fits}) {
        if (f == ExportFormat::Tiff) exports->addSeparator();
        connect(exports->addAction(format_label(f)), &QAction::triggered, this, [this, f] { export_as(f); });
    }
    export_button_ = menu_button(Glyph::Export, tr("Export image (Ctrl+S)"), exports);
    auto* export_key = new QAction(this);
    export_key->setObjectName(QStringLiteral("export"));
    export_key->setShortcut(QKeySequence::Save);
    connect(export_key, &QAction::triggered, this, [this] {
        if (export_button_->isEnabled()) export_button_->showMenu();
    });
    addAction(export_key);
    bar->addSeparator();
    bar->addActions({previous_, next_});
    bar->addSeparator();
    bar->addActions({fit_, actual_, zoom_out_, zoom_in_});
    bar->addSeparator();
    bar->addActions({rotate_left_, rotate_right_});
    bar->addSeparator();
    bar->addActions({stretch_none_, stretch_auto_, show_histogram_});
    auto* inspect = new QMenu(this);
    inspect->addActions({show_stars_, show_tilt_, show_aberration_, show_background_});
    menu_button(Glyph::Inspect, tr("Inspection tools (stars, tilt, aberration, background)"), inspect);
    bar->addSeparator();
    bar->addActions({show_folder_, show_measurements_, show_headers_});
    bar->addSeparator();
    bar->addAction(about_);
}

QAction* MainWindow::action(const char* name) const { return findChild<QAction*>(QLatin1String(name)); }

// ---- Opening and browsing --------------------------------------------------

void MainWindow::open(const QString& path) {
    if (path.isEmpty()) return;
    const QFileInfo info(path);
    if (info.isDir()) open_folder(info.absoluteFilePath());
    else load(info.absoluteFilePath());
}

void MainWindow::open_dialog() {
    const QString start = path_.isEmpty() ? QSettings().value(QStringLiteral("open/folder")).toString()
                                          : QFileInfo(path_).absolutePath();
    const QString file = QFileDialog::getOpenFileName(this, tr("Open an image"), start, open_dialog_filters());
    if (!file.isEmpty()) load(QFileInfo(file).absoluteFilePath());
}

void MainWindow::open_folder_dialog() {
    const QString start = path_.isEmpty() ? QSettings().value(QStringLiteral("open/folder")).toString()
                                          : QFileInfo(path_).absolutePath();
    const QString folder = QFileDialog::getExistingDirectory(this, tr("Open a folder"), start);
    if (!folder.isEmpty()) open_folder(folder);
}

void MainWindow::open_folder(const QString& folder) {
    show_folder_->setChecked(true);
    folder_->set_folder(folder);
    const QStringList files = list_images(folder);
    if (!files.isEmpty()) load(files.first());
    else view_->show_message(tr("No FITS, XISF or camera RAW file in %1").arg(folder));
}

void MainWindow::step(int direction) {
    if (path_.isEmpty()) return;
    // With the table on screen, "next" means the next line, however it is sorted.
    QStringList files;
    if (folder_->isVisible()) files = folder_->displayed_paths();
    qsizetype i = files.indexOf(path_);
    if (i < 0) {
        files = list_images(QFileInfo(path_).absolutePath());
        i = files.indexOf(path_);
    }
    const qsizetype n = files.size();
    if (n == 0) return;
    if (i < 0) i = direction > 0 ? -1 : 0;   // deleted since: start from an end
    const qsizetype to = ((i + direction) % n + n) % n;
    if (files[to] != path_) load(files[to]);
}

void MainWindow::load(const QString& path) {
    path_ = path;
    loading_ = true;
    QSettings().setValue(QStringLiteral("open/folder"), QFileInfo(path).absolutePath());
    view_->set_loading(true);
    sync_folder_panel();
    inspector_.discard(kAnalysis);      // of an image nobody is looking at any more
    inspector_.discard(kDetail);
    inspector_.discard(kPlate);
    inspector_.discard(kBackground);
    loader_.discard(kRender);
    update_enabled();
    update_title();

    const std::uint64_t generation = ++load_generation_;
    const bool stretch = mode_ != StretchMode::None;
    loader_.post(kLoad, [this, generation, path, stretch] {
        Loaded r;
        try {
            auto loaded = fitsx::load_from_file(to_path(path));
            if (loaded.success) {
                if (!loaded.image.auto_stretch)
                    loaded.image.auto_stretch = fitsx::compute_auto_stretch(loaded.image);
                if (stretch) r.stretch = *loaded.image.auto_stretch;
                r.image = std::make_shared<const fitsx::FitsImage>(std::move(loaded.image));
                r.frame = std::make_shared<const RenderedFrame>(render_frame(*r.image, r.stretch));
                if (r.frame->empty()) r.error = tr("The image could not be displayed.");
            } else {
                r.error = QString::fromUtf8(loaded.error);
            }
        } catch (const std::bad_alloc&) {
            r.error = tr("Not enough memory for this image.");
        } catch (const std::exception& e) {
            r.error = QString::fromUtf8(e.what());
        }
        QMetaObject::invokeMethod(this, [this, generation, r = std::move(r)] {
            if (generation == load_generation_) on_loaded(r);   // else: already moved on
        }, Qt::QueuedConnection);
    });
}

void MainWindow::deliver_for(const Image& image, std::function<void()> then) {
    QMetaObject::invokeMethod(this, [this, image, then = std::move(then)] {
        if (image == image_) then();
    }, Qt::QueuedConnection);
}

void MainWindow::on_loaded(const Loaded& r) {
    loading_ = false;
    view_->set_loading(false);
    if (mode_ == StretchMode::Custom) mode_ = StretchMode::Auto;
    analysed_ = detail_requested_ = background_requested_ = false;
    detail_.reset();

    if (!r.error.isEmpty()) {
        // In the window rather than in a dialog: a damaged frame must not stop
        // someone going through a night's folder.
        image_.reset();
        frame_.reset();
        side_->clear();
        view_->show_message(tr("%1 could not be opened.\n%2").arg(QFileInfo(path_).fileName(), r.error));
    } else {
        image_ = r.image;
        image_path_ = path_;
        frame_ = r.frame;
        stretch_ = r.stretch;
        view_->show_frame(frame_);
        // RAW or Auto may have been pressed while the file was loading.
        const auto wanted = stretch_for(mode_);
        if (wanted.shadows != stretch_.shadows || wanted.midtone != stretch_.midtone ||
            wanted.highlights != stretch_.highlights) {
            stretch_ = wanted;
            render();
        }
        side_->set_headers(image_->headers);
        side_->set_analysis_pending();
        request_analysis();
    }
    histogram_->set_image(image_);
    histogram_->set_params(stretch_);
    tilt_->clear();
    refresh_inspection();
    refresh_stretch_actions();
    update_enabled();
    update_title();
}

void MainWindow::request_analysis() {
    inspector_.post(kAnalysis, [this, path = image_path_, image = image_] {
        fitsx::AnalysisResult summary;
        std::shared_ptr<const fitsx::DetailedAnalysis> detail;
        try {
            auto& cache = fitsx::AnalysisCache::instance();
            const std::string key = fitsx::compute_cache_key_from_file(to_path(path));
            const auto known = key.empty() ? std::nullopt : cache.lookup(key);
            if (known) {
                summary = *known;
            } else {
                auto full = fitsx::run_full_analysis(*image);
                summary = full.summary;
                detail = std::make_shared<const fitsx::DetailedAnalysis>(std::move(full.detail));
                if (!key.empty() && summary.success) cache.store(key, summary);
            }
        } catch (const std::exception&) {
            summary = {};   // shown as "analysis failed"
        }
        deliver_for(image, [this, summary, detail] { on_analysed(summary, detail); });
    });
}

void MainWindow::on_analysed(const fitsx::AnalysisResult& r, std::shared_ptr<const fitsx::DetailedAnalysis> detail) {
    analysed_ = true;
    side_->set_analysis(r);
    folder_->model().set_result(image_path_, r);
    if (detail) {
        detail_ = std::move(detail);
        view_->set_stars(detail_);
        if (tilt_->isVisible()) tilt_->set_tilt(fitsx::compute_tilt(*detail_, 3));
    } else {
        request_detail_if_needed();   // the cache keeps the summary, not the stars
    }
    update_enabled();
}

// ---- Stretch ---------------------------------------------------------------

fitsx::StretchParams MainWindow::stretch_for(StretchMode mode) const {
    return mode == StretchMode::Auto && image_ && image_->auto_stretch ? *image_->auto_stretch : fitsx::StretchParams{};
}

void MainWindow::set_stretch_mode(StretchMode mode) {
    mode_ = mode;
    if (image_) {
        stretch_ = stretch_for(mode);
        histogram_->set_params(stretch_);
        render();
    }
    refresh_stretch_actions();
}

void MainWindow::set_custom_stretch(const fitsx::StretchParams& p) {
    if (!image_) return;
    mode_ = StretchMode::Custom;
    stretch_ = p;
    render();
    refresh_stretch_actions();
}

void MainWindow::render() {
    loader_.post(kRender, [this, image = image_, stretch = stretch_] {
        auto frame = std::make_shared<const RenderedFrame>(render_frame(*image, stretch));
        deliver_for(image, [this, frame] {
            if (frame->empty()) return;
            frame_ = frame;
            view_->replace_frame(frame_);
            if (aberration_->isVisible()) aberration_->set_frame(frame_);
        });
    });
}

void MainWindow::refresh_stretch_actions() {
    stretch_none_->setChecked(mode_ == StretchMode::None);
    stretch_auto_->setChecked(mode_ == StretchMode::Auto);
}

// ---- Inspection ------------------------------------------------------------

void MainWindow::refresh_inspection() {
    const int rotation = view_->rotation();
    if (tilt_->isVisible()) {
        tilt_->set_rotation(rotation);
        if (detail_) tilt_->set_tilt(fitsx::compute_tilt(*detail_, 3));
    }
    if (aberration_->isVisible()) {
        aberration_->set_rotation(rotation);
        aberration_->set_image(image_, frame_);
        if (aberration_->needs_plate()) request_plate();
    }
    refresh_background();
    request_detail_if_needed();
}

void MainWindow::request_detail_if_needed() {
    if (!analysed_ || !image_ || detail_ || detail_requested_) return;
    if (!show_stars_->isChecked() && !tilt_->isVisible()) return;
    detail_requested_ = true;
    inspector_.post(kDetail, [this, image = image_] {
        auto detail = std::make_shared<const fitsx::DetailedAnalysis>(fitsx::run_detailed_analysis(*image));
        deliver_for(image, [this, detail] {
            detail_ = detail;
            view_->set_stars(detail_);
            if (tilt_->isVisible()) tilt_->set_tilt(fitsx::compute_tilt(*detail_, 3));
        });
    });
}

void MainWindow::request_plate() {
    if (!image_) return;
    inspector_.post(kPlate, [this, image = image_, grid = aberration_->grid()] {
        fitsx::PsfPlate plate;
        try {
            plate = fitsx::compute_psf_plate(*image, grid, 4);
        } catch (const std::exception&) {
            // Shown as "not enough stars".
        }
        deliver_for(image, [this, grid, plate = std::move(plate)] {
            if (grid == aberration_->grid()) aberration_->set_plate(plate);
        });
    });
}

void MainWindow::refresh_background() {
    if (!background_->isVisible()) return;
    background_->set_rotation(view_->rotation());
    if (!image_) {
        background_->clear();
        return;
    }
    if (background_requested_) return;
    background_requested_ = true;
    background_->set_busy();
    inspector_.post(kBackground, [this, image = image_] {
        fitsx::BackgroundMap map;
        try {
            map = fitsx::compute_background(*image);
        } catch (const std::exception&) {
            // Shown as an empty map.
        }
        deliver_for(image, [this, map = std::move(map)] { background_->set_map(map); });
    });
}

// ---- Export ----------------------------------------------------------------

void MainWindow::export_as(ExportFormat f) {
    if (!image_) return;
    ExportRequest req;
    req.format = f;
    req.source = image_path_;
    req.image = image_;
    req.stretch = stretch_;
    req.rotation = view_->rotation();

    // The FITS export wants the original mosaic, which is no longer in memory.
    // Asked before the file name, so that no surprise comes after it.
    if (f == ExportFormat::Fits) {
        const QString problem = fits_source_problem(image_path_, *image_, req.rotation);
        if (!problem.isEmpty()) {
            const auto answer = QMessageBox::warning(
                this, tr("Export FITS"),
                problem + QStringLiteral("\n\n") +
                    tr("NuxStellar can still write a FITS from the image in memory, but for a one-shot-colour frame "
                       "that image has already been debayered and white balanced: it is not the raw sensor "
                       "mosaic.\n\nExport the processed image anyway?"),
                QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
            if (answer != QMessageBox::Yes) return;
            req.allow_memory_fits = true;
        }
    }

    QString stem = QFileInfo(image_path_).fileName();
    if (stem.endsWith(QLatin1String(".fz"), Qt::CaseInsensitive)) stem.chop(3);
    stem = QFileInfo(stem).completeBaseName();
    const QString suffix = default_suffix(f);
    const QString folder =
        QSettings().value(QStringLiteral("export/folder"), QFileInfo(image_path_).absolutePath()).toString();
    QString file = QFileDialog::getSaveFileName(
        this, tr("Export image"), QDir(folder).filePath(stem + QLatin1Char('.') + suffix),
        QStringLiteral("%1 (*.%2)").arg(format_label(f).section(QStringLiteral(" — "), 0, 0), suffix));
    if (file.isEmpty()) return;
    if (QFileInfo(file).suffix().isEmpty()) {
        file += QLatin1Char('.') + suffix;
        // The dialog only asked about the name as it was typed.
        if (QFileInfo::exists(file) &&
            QMessageBox::question(this, tr("Export image"), tr("%1 already exists. Replace it?").arg(QFileInfo(file).fileName())) !=
                QMessageBox::Yes)
            return;
    }
    QSettings().setValue(QStringLiteral("export/folder"), QFileInfo(file).absolutePath());

    req.destination = file;
    ++exports_running_;
    export_status_ = tr("Exporting…");
    update_enabled();
    update_title();
    exporter_.post([this, req] {
        ExportOutcome out;
        try {
            out = run_export(req);
        } catch (const std::bad_alloc&) {
            out.error = tr("Not enough memory to export this image.");
        } catch (const std::exception& e) {
            out.error = QString::fromUtf8(e.what());
        }
        QMetaObject::invokeMethod(this, [this, out, to = req.destination] { on_exported(out, to); },
                                  Qt::QueuedConnection);
    });
}

void MainWindow::on_exported(const ExportOutcome& out, const QString& destination) {
    --exports_running_;
    const QString name = QFileInfo(destination).fileName();
    export_status_ = out.success ? tr("Exported %1").arg(name) : QString();
    update_enabled();
    update_title();
    if (!out.success && !out.cancelled)
        QMessageBox::warning(this, tr("Export image"), tr("%1 was not exported.\n%2").arg(name, out.error));
    if (closing_ && exports_running_ == 0) close();
}

// ---- Desktop ---------------------------------------------------------------

void MainWindow::copy_measurements() {
    QApplication::clipboard()->setText(QFileInfo(image_path_).fileName() + QLatin1Char('\n') + side_->measurements_text());
}

void MainWindow::reveal(const QString& path) {
    if (path.isEmpty()) return;
    // Every major file manager answers this and selects the file. Otherwise,
    // just open the folder.
    auto call = QDBusMessage::createMethodCall(
        QStringLiteral("org.freedesktop.FileManager1"), QStringLiteral("/org/freedesktop/FileManager1"),
        QStringLiteral("org.freedesktop.FileManager1"), QStringLiteral("ShowItems"));
    call << QStringList{QUrl::fromLocalFile(path).toString(QUrl::FullyEncoded)} << QString();
    auto* watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(call), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [path](QDBusPendingCallWatcher* w) {
        if (QDBusPendingReply<>(*w).isError())
            QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(path).absolutePath()));
        w->deleteLater();
    });
}

void MainWindow::sync_folder_panel() {
    if (!show_folder_->isChecked() || path_.isEmpty()) return;   // hidden: reads nothing
    folder_->set_folder(QFileInfo(path_).absolutePath());
    folder_->set_current(path_);
}

void MainWindow::update_title() {
    QString title = QStringLiteral("NuxStellar");
    if (!export_status_.isEmpty()) title.prepend(export_status_ + QStringLiteral(" — "));
    if (view_->has_frame())
        title.prepend(QStringLiteral("%1% — ").arg(qRound(view_->zoom() * 100)));
    if (!path_.isEmpty()) title.prepend(QFileInfo(path_).fileName() + QStringLiteral(" — "));
    setWindowTitle(title);
}

void MainWindow::update_enabled() {
    previous_->setEnabled(!path_.isEmpty());
    next_->setEnabled(!path_.isEmpty());
    reveal_->setEnabled(!path_.isEmpty());
    for (QAction* a : {fit_, actual_, zoom_in_, zoom_out_, rotate_left_, rotate_right_}) a->setEnabled(image_ != nullptr);
    copy_->setEnabled(image_ && analysed_);
    export_button_->setEnabled(image_ && exports_running_ == 0);
}

void MainWindow::contextMenuEvent(QContextMenuEvent* e) {
    if (!view_->rect().contains(view_->mapFrom(this, e->pos()))) return;
    QMenu menu(this);
    menu.addAction(open_);
    menu.addAction(open_folder_);
    menu.addSeparator();
    menu.addAction(copy_);
    menu.addAction(reveal_);
    QMenu* exports = menu.addMenu(tr("Export image"));
    exports->addActions(export_button_->menu()->actions());
    exports->setEnabled(export_button_->isEnabled());
    menu.exec(e->globalPos());
}

void MainWindow::dragEnterEvent(QDragEnterEvent* e) {
    const auto urls = e->mimeData()->urls();
    if (!urls.isEmpty() && urls.first().isLocalFile()) e->acceptProposedAction();
}

void MainWindow::dropEvent(QDropEvent* e) {
    const auto urls = e->mimeData()->urls();
    if (urls.isEmpty()) return;
    e->acceptProposedAction();
    open(urls.first().toLocalFile());
}

void MainWindow::closeEvent(QCloseEvent* e) {
    // An export under way is finished first: the user asked for that file.
    if (exports_running_ > 0) {
        closing_ = true;
        export_status_ = tr("Finishing the export, then closing…");
        update_title();
        e->ignore();
        return;
    }
    QSettings s;
    s.setValue(QStringLiteral("window/geometry"), saveGeometry());
    s.setValue(QStringLiteral("window/columns"), columns_->saveState());
    s.setValue(QStringLiteral("window/rows"), rows_->saveState());
    s.setValue(QStringLiteral("window/measurements"), show_measurements_->isChecked());
    s.setValue(QStringLiteral("window/headers"), show_headers_->isChecked());
    s.setValue(QStringLiteral("window/folder"), show_folder_->isChecked());
    for (QWidget* w : std::initializer_list<QWidget*>{histogram_, tilt_, aberration_, background_}) w->hide();
    QMainWindow::closeEvent(e);
}

}  // namespace nux
