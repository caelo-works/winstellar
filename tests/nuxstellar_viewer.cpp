// NuxStellar's viewer: its real windows on Qt's "offscreen" platform, its
// exports read back, and its command line run as a separate process.

#include "exporter.h"
#include "file_info.h"
#include "folder_model.h"
#include "folder_panel.h"
#include "histogram_window.h"
#include "image_view.h"
#include "job_runner.h"
#include "main_window.h"
#include "tool_window.h"

#include "fits_core/analysis.h"
#include "fits_core/fits_loader.h"
#include "fits_core/fits_stretch.h"
#include "helpers/synth_fits.h"
#include "helpers/synth_xisf.h"

#include <gtest/gtest.h>

#include <QAction>
#include <QApplication>
#include <QFile>
#include <QFileDialog>
#include <QImageReader>
#include <QProcess>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QSignalSpy>
#include <QTableView>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <QtEndian>

#include <zlib.h>

#include <atomic>
#include <cmath>
#include <filesystem>
#include <map>
#include <thread>

using namespace nux;

namespace {

constexpr int kWait = 20000;   // generous: sanitizer builds and busy CI machines

template <typename F>
bool wait_for(F done, int ms = kWait) {
    return QTest::qWaitFor(done, ms);
}

QString write_stars(const QTemporaryDir& dir, const QString& name, int w = 200, int h = 120, unsigned seed = 1,
                    std::vector<std::pair<std::string, std::string>> keys = {}) {
    auto spec = wst::make_star_field(w, h, 12, 1000.0f, 25.0f, 30000.0f, 1.8f, seed);
    spec.extra_keywords = std::move(keys);
    const QString path = dir.filePath(name);
    EXPECT_FALSE(wst::write_synth_fits(QFile::encodeName(path).toStdString(), spec).empty());
    return path;
}

void write_bytes(const QString& path, const QByteArray& data) {
    QFile f(path);
    ASSERT_TRUE(f.open(QIODevice::WriteOnly));
    f.write(data);
}

std::shared_ptr<const fitsx::FitsImage> load(const QString& path) {
    auto r = fitsx::load_from_file(QFile::encodeName(path).toStdString());
    EXPECT_TRUE(r.success) << r.error;
    return std::make_shared<const fitsx::FitsImage>(std::move(r.image));
}

// Just enough of a TIFF reader to check ours, written from the specification
// rather than from the writer.
struct Tiff {
    std::map<quint16, std::vector<quint32>> tags;
    std::map<quint16, QByteArray> texts;
    std::vector<quint16> samples;

    explicit Tiff(const QString& path) {
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly)) return;
        const QByteArray b = f.readAll();
        const auto u16 = [&](qsizetype at) { return qFromLittleEndian<quint16>(b.constData() + at); };
        const auto u32 = [&](qsizetype at) { return qFromLittleEndian<quint32>(b.constData() + at); };
        if (b.size() < 8 || b.left(2) != "II" || u16(2) != 42) return;
        const qsizetype dir = u32(4);
        quint16 last = 0;
        for (int i = 0; i < u16(dir); ++i) {
            const qsizetype e = dir + 2 + 12 * i;
            const quint16 tag = u16(e), type = u16(e + 2);
            EXPECT_GT(tag, last) << "tags must be sorted";
            last = tag;
            const quint32 n = u32(e + 4);
            const qsizetype unit = type == 3 ? 2 : type == 4 ? 4 : type == 5 ? 8 : 1;
            const qsizetype at = unit * n <= 4 ? e + 8 : u32(e + 8);
            if (type == 2) texts[tag] = b.mid(at, n - 1);
            else
                for (quint32 k = 0; k < n; ++k)
                    tags[tag].push_back(type == 3 ? u16(at + 2 * k) : u32(at + unit * k));
        }
        const size_t w = tags[256].at(0), h = tags[257].at(0), c = tags[277].at(0);
        for (size_t s = 0; s < tags[273].size(); ++s) {
            const size_t rows = std::min<size_t>(tags[278].at(0), h - s * tags[278].at(0));
            std::vector<quint16> px(w * c * rows);
            uLongf size = static_cast<uLongf>(px.size() * 2);
            ASSERT_OK(uncompress(reinterpret_cast<Bytef*>(px.data()), &size,
                                 reinterpret_cast<const Bytef*>(b.constData()) + tags[273][s], tags[279].at(s)));
            for (size_t y = 0; y < rows; ++y)
                for (size_t x = c; x < w * c; ++x)
                    px[y * w * c + x] = static_cast<quint16>(px[y * w * c + x] + px[y * w * c + x - c]);
            samples.insert(samples.end(), px.begin(), px.end());
        }
    }
    static void ASSERT_OK(int code) { EXPECT_EQ(code, Z_OK); }
};

class Viewer : public ::testing::Test {
protected:
    void SetUp() override { ASSERT_TRUE(dir.isValid()); }
    QTemporaryDir dir;
};

QString shown_name(const MainWindow& w) { return QFileInfo(w.current_path()).fileName(); }

bool settled(MainWindow& w) {
    // The title names the file asked for; its measurements arrive last.
    return wait_for([&] { return w.view().has_frame() && w.is_idle(); });
}

}  // namespace

// ---- Background threads ----------------------------------------------------

TEST(JobRunner, OnlyTheNewestWaitingJobRuns) {
    std::atomic<int> last{0}, runs{0};
    std::atomic<bool> release{false};
    {
        LatestJobRunner r(2);
        r.post(0, [&] { while (!release) std::this_thread::yield(); });
        QTest::qWait(20);
        for (int i = 1; i <= 50; ++i) r.post(1, [&, i] { last = i; ++runs; });
        release = true;
        ASSERT_TRUE(wait_for([&] { return last == 50; }));
    }
    EXPECT_EQ(runs, 1);
}

TEST(JobRunner, AFailingJobDoesNotStopTheNextOne) {
    std::atomic<bool> ran{false};
    LatestJobRunner r(1);
    r.post(0, [] { throw std::runtime_error("expected by this test"); });
    QTest::qWait(20);
    r.post(0, [&] { ran = true; });
    EXPECT_TRUE(wait_for([&] { return ran.load(); }));
}

TEST(JobRunner, QueuedJobsAllRunInOrderEvenAtShutdown) {
    std::vector<int> order;
    {
        QueuedJobRunner r;
        for (int i = 0; i < 20; ++i) r.post([&, i] { order.push_back(i); });
    }
    ASSERT_EQ(order.size(), 20u);
    EXPECT_TRUE(std::is_sorted(order.begin(), order.end()));
}

// ---- File names ------------------------------------------------------------

TEST(NaturalOrder, NumbersCompareAsNumbers) {
    QStringList names{"light_10.fits", "Light_9.fits", "light_009b.fits", "light_1.fits", "dark.fits", "light.fits"};
    std::sort(names.begin(), names.end(), natural_less);
    EXPECT_EQ(names, (QStringList{"dark.fits", "light.fits", "light_1.fits", "Light_9.fits", "light_009b.fits",
                                  "light_10.fits"}));
    EXPECT_FALSE(natural_less("a", "a"));
}

// ---- Exports ---------------------------------------------------------------

TEST_F(Viewer, GreyTiffHoldsTheSourceValuesRotated) {
    std::vector<uint16_t> px(70 * 150);
    for (size_t i = 0; i < px.size(); ++i) px[i] = static_cast<uint16_t>(i * 37 % 65521);
    const QString in = dir.filePath("in.fits"), out = dir.filePath("out.tif");
    ASSERT_FALSE(wst::write_synth_fits_u16(in.toStdString(), 70, 150, px, {}, {}).empty());
    ExportRequest req;
    req.format = ExportFormat::Tiff;
    req.source = in;
    req.destination = out;
    req.image = load(in);
    req.rotation = 90;
    const auto r = run_export(req);
    ASSERT_TRUE(r.success) << r.error.toStdString();

    const Tiff t(out);
    ASSERT_EQ(t.tags.at(256).at(0), 150u);
    ASSERT_EQ(t.tags.at(257).at(0), 70u);
    EXPECT_EQ(t.tags.at(262).at(0), 1u);
    EXPECT_TRUE(t.texts.at(305).startsWith("NuxStellar"));
    EXPECT_TRUE(t.texts.at(270).contains("verbatim")) << t.texts.at(270).toStdString();
    // Clockwise: the top row comes from the left column, bottom to top.
    const auto& img = *req.image;
    for (int y = 0; y < 70; ++y)
        for (int x = 0; x < 150; ++x)
            ASSERT_EQ(t.samples[static_cast<size_t>(y * 150 + x)],
                      static_cast<quint16>(img.data[static_cast<size_t>((149 - x) * 70 + y)]))
                << x << "," << y;
}

TEST_F(Viewer, ColourTiffHasThreeChannelsAndSaysHowToReadThem) {
    std::vector<float> r(90 * 40), g(r.size()), b(r.size());
    for (size_t i = 0; i < r.size(); ++i) {
        r[i] = 0.1f + 0.00001f * static_cast<float>(i);
        g[i] = 0.3f;
        b[i] = 0.9f - r[i];
    }
    const QString in = dir.filePath("rgb.fits"), out = dir.filePath("rgb.tif");
    ASSERT_FALSE(wst::write_synth_fits_rgb_cube(in.toStdString(), 90, 40, r, g, b).empty());
    ExportRequest req;
    req.format = ExportFormat::Tiff;
    req.source = in;
    req.destination = out;
    req.image = load(in);
    ASSERT_TRUE(run_export(req).success);
    const Tiff t(out);
    EXPECT_EQ(t.tags.at(277).at(0), 3u);
    EXPECT_EQ(t.tags.at(262).at(0), 2u);
    ASSERT_EQ(t.samples.size(), 90u * 40 * 3);
    const QString text = QString::fromUtf8(t.texts.at(270));
    const auto range = QRegularExpression(QStringLiteral(R"(\[([0-9.e+-]+), ([0-9.e+-]+)\])")).match(text);
    ASSERT_TRUE(range.hasMatch()) << text.toStdString();   // a decimal point in every language
    const double lo = range.captured(1).toDouble(), hi = range.captured(2).toDouble();
    const auto value = [&](size_t i) { return lo + t.samples[i] * (hi - lo) / 65535; };
    for (size_t i : {size_t{0}, size_t{1234}, r.size() - 1}) {
        EXPECT_NEAR(value(3 * i), req.image->data[i], 1e-4);
        EXPECT_NEAR(value(3 * i + 1), req.image->data_g[i], 1e-4);
        EXPECT_NEAR(value(3 * i + 2), req.image->data_b[i], 1e-4);
    }
}

TEST_F(Viewer, DisplayExportsMatchTheScreen) {
    const QString in = write_stars(dir, "in.fits");
    const auto img = load(in);
    for (ExportFormat f : {ExportFormat::Png, ExportFormat::Jpeg}) {
        ExportRequest req;
        req.format = f;
        req.source = in;
        req.destination = dir.filePath("out." + default_suffix(f));
        req.image = img;
        req.stretch = fitsx::compute_auto_stretch(*img);
        req.rotation = 270;
        ASSERT_TRUE(run_export(req).success);
        QImageReader reader(req.destination);
        const QImage got = reader.read();
        ASSERT_EQ(got.size(), QSize(120, 200));
        EXPECT_TRUE(got.text("Software").startsWith("NuxStellar")) << got.text("Software").toStdString();
        const QImage want = render_frame(*img, req.stretch).full().transformed(QTransform().rotate(270));
        if (f == ExportFormat::Png) {
            EXPECT_EQ(got.convertToFormat(QImage::Format_RGB32), want.convertToFormat(QImage::Format_RGB32));
        }
    }
}

TEST_F(Viewer, AFailedExportLeavesTheExistingFileAlone) {
    const QString in = write_stars(dir, "in.fits"), out = dir.filePath("keep.tif");
    write_bytes(out, "precious");
    ExportRequest req;
    req.format = ExportFormat::Tiff;
    req.source = in;
    req.destination = out;
    req.image = load(in);
    const auto r = run_export(req, [] { return true; });
    EXPECT_TRUE(r.cancelled);
    QFile f(out);
    ASSERT_TRUE(f.open(QIODevice::ReadOnly));
    EXPECT_EQ(f.readAll(), "precious");
    EXPECT_EQ(QDir(dir.path()).entryList(QDir::Files | QDir::Hidden).size(), 2);

    req.destination = dir.filePath("no/such/folder/out.tif");
    const auto r2 = run_export(req);
    EXPECT_FALSE(r2.success);
    EXPECT_FALSE(r2.error.isEmpty());
}

TEST_F(Viewer, FitsExportKeepsTheHeaders) {
    const QString in = write_stars(dir, "in.fits", 200, 120, 1, {{"OBJECT", "M 16"}}), out = dir.filePath("out.fits");
    ExportRequest req;
    req.format = ExportFormat::Fits;
    req.source = in;
    req.destination = out;
    req.image = load(in);
    req.rotation = 90;
    ASSERT_TRUE(run_export(req).success);
    const auto back = load(out);
    EXPECT_EQ(back->width, 120);
    EXPECT_STREQ(back->find_header("OBJECT"), "M 16");
}

// ---- Picture geometry ------------------------------------------------------

TEST_F(Viewer, ZoomKeepsThePointUnderTheCursor) {
    ImageView v;
    v.resize(640, 480);
    v.show();
    v.show_frame(std::make_shared<RenderedFrame>(render_frame(*load(write_stars(dir, "a.fits", 2000, 1500)), {})));
    EXPECT_NEAR(v.zoom(), 0.32, 1e-6);
    const QPointF cursor(500, 130);
    for (int turn = 0; turn < 4; ++turn) {
        v.zoom_actual();
        const QPointF before = v.to_image(cursor);
        v.zoom_at(3.7, cursor);
        const QPointF after = v.to_image(cursor);
        EXPECT_NEAR(before.x(), after.x(), 0.6) << turn;   // the corner is on whole pixels
        EXPECT_NEAR(before.y(), after.y(), 0.6) << turn;
        v.zoom_to_fit();
        v.rotate(90);
    }
    v.zoom_by(1e-9);
    EXPECT_NEAR(v.zoom(), 0.32, 1e-6);
    v.zoom_by(1e9);
    EXPECT_EQ(v.zoom(), 64.0);
}

TEST_F(Viewer, RotationIsClockwise) {
    ImageView v;
    v.resize(400, 400);
    v.show_frame(std::make_shared<RenderedFrame>(render_frame(*load(write_stars(dir, "a.fits", 400, 200)), {})));
    v.rotate(90);
    const QPointF p = v.from_image({0, 0});   // top left goes to the top right
    EXPECT_NEAR(p.x(), 300, 1);
    EXPECT_NEAR(p.y(), 0, 1);
}

TEST_F(Viewer, ActualSizeShowsExactPixelsEvenInAVeryWideMosaic) {
    // Wider than the 32767 pixels Qt's scaler can address.
    auto frame = std::make_shared<RenderedFrame>();
    QImage img(40000, 64, QImage::Format_RGB32);
    for (int y = 0; y < img.height(); ++y)
        for (int x = 0; x < img.width(); ++x)
            reinterpret_cast<QRgb*>(img.scanLine(y))[x] = qRgb(x & 255, x >> 8, y);
    frame->levels.push_back(img);
    ImageView v;
    v.resize(300, 200);
    v.show_frame(frame);
    v.zoom_actual();
    // Drag to the far right.
    for (int i = 0; i < 150; ++i) {
        QTest::mousePress(&v, Qt::LeftButton, {}, {290, 100});
        QTest::mouseMove(&v, {5, 100});
        QTest::mouseRelease(&v, Qt::LeftButton, {}, {5, 100});
    }
    const QImage shot = v.grab().toImage();
    for (int x : {0, 1, 150, 299}) {
        const QPointF at = v.to_image(QPointF(x + 0.5, 100.5));
        EXPECT_EQ(shot.pixel(x, 100), img.pixel(static_cast<int>(at.x()), static_cast<int>(at.y()))) << x;
    }
    EXPECT_NEAR(v.to_image({300, 100}).x(), 40000, 1);
}

TEST(Frame, ReducedCopiesAreAverages) {
    fitsx::FitsImage img;
    img.width = 2101;
    img.height = 1301;
    img.source_max = 1.0;
    img.data.resize(img.pixel_count());
    for (size_t i = 0; i < img.data.size(); ++i) img.data[i] = i % 2 ? 1.0f : 0.0f;   // checkerboard
    const auto f = render_frame(img, {});
    ASSERT_EQ(f.levels.size(), 3u);
    EXPECT_EQ(f.levels[1].size(), QSize(1051, 651));
    EXPECT_NEAR(qGray(f.levels[2].pixel(100, 100)), 128, 2);
    EXPECT_EQ(f.level_for(1.0), 0);
    EXPECT_EQ(f.level_for(0.51), 0);
    EXPECT_EQ(f.level_for(0.5), 1);
    EXPECT_EQ(f.level_for(0.1), 2);
}

// ---- Folder table ----------------------------------------------------------

TEST_F(Viewer, FolderColumnsMatchTheFiles) {
    write_stars(dir, "light_2.fits", 200, 120, 2,
                {{"OBJECT", "M 31"}, {"FILTER", "Ha"}, {"EXPTIME", "300.5"}, {"GAIN", "100"},
                 {"DATE-OBS", "2026-05-23T01:26:58.5"}, {"CCD-TEMP", "-9.96"}});
    write_stars(dir, "light_10.FITS", 64, 48, 3);
    const auto xisf = wst::make_synth_xisf(16, 8, std::vector<float>(128, 0.5f), "OBJECT", "NGC 7000");
    write_bytes(dir.filePath("light_1.xisf"), QByteArray(reinterpret_cast<const char*>(xisf.data()), static_cast<qsizetype>(xisf.size())));
    write_bytes(dir.filePath("broken.fits"), "not a picture");
    write_bytes(dir.filePath("notes.txt"), "ignored");

    FolderModel m;
    m.set_folder(dir.path());
    const auto cell = [&](const QString& name, Column c) {
        return m.index(m.row_of(dir.filePath(name)), static_cast<int>(c)).data().toString();
    };
    ASSERT_TRUE(wait_for([&] { return m.rowCount() == 4 && !cell("light_1.xisf", Column::Object).isEmpty() &&
                                      !cell("light_2.fits", Column::Object).isEmpty(); }));
    EXPECT_EQ(cell("light_2.fits", Column::Object), "M 31");
    EXPECT_EQ(cell("light_2.fits", Column::Filter), "Ha");
    EXPECT_EQ(cell("light_2.fits", Column::Exposure), "300.50");
    EXPECT_EQ(cell("light_2.fits", Column::Gain), "100");
    EXPECT_EQ(cell("light_2.fits", Column::SensorTemp), "-10.0");
    EXPECT_EQ(cell("light_2.fits", Column::DateObs), "2026-05-23 01:26:58");
    EXPECT_EQ(cell("light_2.fits", Column::Dimensions), "200 × 120");
    EXPECT_EQ(cell("light_1.xisf", Column::Object), "NGC 7000");
    EXPECT_TRUE(cell("light_2.fits", Column::Hfr).isEmpty());

    m.measure_all();
    ASSERT_TRUE(wait_for([&] { return m.measuring_total() == 0; }));
    const auto r = fitsx::run_analysis(*load(dir.filePath("light_2.fits")));
    ASSERT_GT(r.star_count, 0);
    EXPECT_EQ(cell("light_2.fits", Column::Stars), QString::number(r.star_count));
    EXPECT_EQ(cell("light_2.fits", Column::Hfr), QString::number(r.hfr_median, 'f', 2));
    EXPECT_EQ(m.measured_count(), 3);
    EXPECT_EQ(m.to_measure(), 0);

    // Best first or worst first, frames without a value stay at the bottom.
    FolderSortProxy p;
    p.setSourceModel(&m);
    for (auto order : {Qt::AscendingOrder, Qt::DescendingOrder}) {
        p.sort(static_cast<int>(Column::Object), order);
        const auto name = [&](int row) { return p.index(row, 0).data().toString(); };
        EXPECT_EQ(name(0), order == Qt::AscendingOrder ? "light_2.fits" : "light_1.xisf");
        EXPECT_EQ(name(2), "broken.fits");
        EXPECT_EQ(name(3), "light_10.FITS");
    }
}

TEST_F(Viewer, FolderFollowsNewAndDeletedFrames) {
    write_stars(dir, "a.fits");
    FolderModel m;
    m.set_folder(dir.path());
    ASSERT_TRUE(wait_for([&] { return m.rowCount() == 1; }));
    write_stars(dir, "b.fits", 200, 120, 5, {{"OBJECT", "new"}});
    ASSERT_TRUE(wait_for([&] {
        return m.rowCount() == 2 && m.index(m.row_of(dir.filePath("b.fits")), static_cast<int>(Column::Object)).data() == "new";
    }));
    QFile::remove(dir.filePath("a.fits"));
    EXPECT_TRUE(wait_for([&] { return m.rowCount() == 1 && m.row_of(dir.filePath("b.fits")) == 0; }));
    m.set_folder({});
    EXPECT_EQ(m.rowCount(), 0);
}

// ---- Main window -----------------------------------------------------------

TEST_F(Viewer, BrowsesTheFolderAndGetsPastABrokenFile) {
    write_stars(dir, "1.fits", 200, 120, 1);
    write_bytes(dir.filePath("2.fits"), "broken");
    write_stars(dir, "10.fits", 100, 80, 2);
    MainWindow w;
    w.resize(900, 600);
    w.show();
    EXPECT_FALSE(w.action("next")->isEnabled());
    w.open(dir.filePath("1.fits"));
    ASSERT_TRUE(settled(w));
    EXPECT_TRUE(w.windowTitle().startsWith("1.fits — "));

    QTest::keyClick(&w, Qt::Key_Right);
    EXPECT_EQ(shown_name(w), "2.fits");
    ASSERT_TRUE(wait_for([&] { return !w.view().has_frame(); }));
    EXPECT_FALSE(w.action("fit")->isEnabled());
    QTest::keyClick(&w, Qt::Key_PageDown);
    EXPECT_EQ(shown_name(w), "10.fits");
    ASSERT_TRUE(settled(w));
    QTest::keyClick(&w, Qt::Key_Right);   // wraps around
    EXPECT_EQ(shown_name(w), "1.fits");
    QTest::keyClick(&w, Qt::Key_Left);
    EXPECT_EQ(shown_name(w), "10.fits");
    // Faster than the files load: the last one asked for wins.
    for (int i = 0; i < 31; ++i) QTest::keyClick(&w, Qt::Key_Right);
    EXPECT_EQ(shown_name(w), "1.fits");
    ASSERT_TRUE(settled(w));
    EXPECT_NEAR(w.view().from_image({200, 0}).x() - w.view().from_image({0, 0}).x(), 200 * w.view().zoom(), 1);
}

TEST_F(Viewer, NextFollowsTheSortedTable) {
    write_stars(dir, "a.fits", 200, 120, 1, {{"EXPTIME", "30"}});
    write_stars(dir, "b.fits", 200, 120, 2, {{"EXPTIME", "300"}});
    write_stars(dir, "c.fits", 200, 120, 3, {{"EXPTIME", "120"}});
    MainWindow w;
    w.resize(1000, 700);
    w.show();
    w.open(dir.path());   // a folder: shows the table and the first frame
    EXPECT_EQ(shown_name(w), "a.fits");
    ASSERT_TRUE(settled(w));
    auto& panel = w.folder_panel();
    ASSERT_TRUE(panel.isVisible());
    const int exposure = static_cast<int>(Column::Exposure);
    ASSERT_TRUE(wait_for([&] {
        auto& m = panel.model();
        return m.rowCount() == 3 && m.index(2, exposure).data().toString() == "120.00";
    }));
    panel.table().sortByColumn(exposure, Qt::DescendingOrder);
    EXPECT_EQ(shown_name(w), "a.fits");   // sorting opens nothing
    QTest::keyClick(&w, Qt::Key_Left);
    EXPECT_EQ(shown_name(w), "c.fits");
    ASSERT_TRUE(settled(w));
    QTest::keyClick(&panel.table(), Qt::Key_Up);   // and so do the arrows in the table
    EXPECT_EQ(shown_name(w), "b.fits");
    ASSERT_TRUE(settled(w));
    EXPECT_EQ(panel.table().currentIndex().row(), 0);
    // The open frame was measured: its line shows it.
    EXPECT_FALSE(panel.model().index(1, static_cast<int>(Column::Stars)).data().toString().isEmpty());
}

TEST_F(Viewer, RawStretchStaysOnFromOneFrameToTheNext) {
    write_stars(dir, "1.fits");
    write_stars(dir, "2.fits", 200, 120, 9);
    MainWindow w;
    w.show();
    w.open(dir.filePath("1.fits"));
    ASSERT_TRUE(settled(w));
    const auto mean = [&] { return w.view().grab().toImage().scaled(1, 1, Qt::IgnoreAspectRatio, Qt::SmoothTransformation).pixelColor(0, 0).lightnessF(); };
    const double stretched = mean();
    w.action("stretch_none")->trigger();
    EXPECT_TRUE(wait_for([&] { return mean() < stretched / 2; }));
    QTest::keyClick(&w, Qt::Key_Right);
    ASSERT_TRUE(settled(w));
    EXPECT_LT(mean(), stretched / 2);
    EXPECT_TRUE(w.action("stretch_none")->isChecked());
    EXPECT_FALSE(w.action("stretch_auto")->isChecked());
    w.action("stretch_auto")->trigger();
    EXPECT_TRUE(wait_for([&] { return mean() > stretched / 2; }));
}

TEST_F(Viewer, StretchChosenWhileLoadingApplies) {
    write_stars(dir, "1.fits");
    write_stars(dir, "2.fits", 200, 120, 9);
    MainWindow w;
    w.show();
    w.open(dir.filePath("1.fits"));
    ASSERT_TRUE(settled(w));
    const auto mean = [&] { return w.view().grab().toImage().scaled(1, 1, Qt::IgnoreAspectRatio, Qt::SmoothTransformation).pixelColor(0, 0).lightnessF(); };
    const double stretched = mean();
    w.action("next")->trigger();
    w.action("stretch_none")->trigger();
    ASSERT_TRUE(settled(w));
    EXPECT_TRUE(wait_for([&] { return mean() < stretched / 2; }));
    w.action("next")->trigger();
    w.action("stretch_auto")->trigger();
    ASSERT_TRUE(settled(w));
    EXPECT_TRUE(wait_for([&] { return mean() > stretched / 2; }));
}

TEST_F(Viewer, HistogramHandlesStayInOrder) {
    HistogramWindow h(nullptr);
    h.set_image(load(write_stars(dir, "a.fits")));
    h.set_params({0.2f, 0.8f, 0.25f});
    h.show();
    auto* canvas = h.findChild<HistogramCanvas*>();
    ASSERT_TRUE(canvas);
    QSignalSpy edited(&h, &HistogramWindow::params_edited);
    const auto drag = [&](HistogramCanvas::Handle from, QPointF to) {
        QTest::mousePress(canvas, Qt::LeftButton, {}, canvas->handle_position(from).toPoint());
        QTest::mouseMove(canvas, to.toPoint());
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, to.toPoint());
    };
    drag(HistogramCanvas::Handle::Shadows, {5000, 0});   // pushed past the highlights
    EXPECT_GT(edited.count(), 0);
    EXPECT_LT(h.params().shadows, h.params().highlights);
    EXPECT_GT(h.params().shadows, 0.79f);
    h.set_params({0.2f, 0.8f, 0.25f});
    drag(HistogramCanvas::Handle::Midtone,
         (canvas->handle_position(HistogramCanvas::Handle::Shadows) + canvas->handle_position(HistogramCanvas::Handle::Highlights)) / 2);
    EXPECT_NEAR(h.params().midtone, 0.5f, 0.02f);
}

TEST_F(Viewer, InspectionWindowsFollowTheImageAndCanBeClosed) {
    write_stars(dir, "1.fits", 900, 820);
    write_stars(dir, "2.fits", 900, 820, 4);
    MainWindow w;
    w.show();
    w.open(dir.filePath("1.fits"));
    ASSERT_TRUE(settled(w));
    for (const char* name : {"histogram", "tilt", "aberration", "background", "stars"}) w.action(name)->trigger();
    QTest::keyClick(&w, Qt::Key_R);
    QTest::keyClick(&w, Qt::Key_Right);
    ASSERT_TRUE(settled(w));
    int open = 0;
    for (auto* tool : w.findChildren<ToolWindow*>()) {
        EXPECT_FALSE(tool->grab().isNull());
        open += tool->isVisible();
        tool->close();
    }
    EXPECT_EQ(open, 4);
    for (const char* name : {"histogram", "tilt", "aberration", "background"})
        EXPECT_FALSE(w.action(name)->isChecked()) << name;
}

TEST_F(Viewer, TheTableOpensOnTheCurrentFrame) {
    for (int i = 0; i < 60; ++i) QFile::copy(i ? dir.filePath("f0.fits") : write_stars(dir, "f0.fits"), dir.filePath(QStringLiteral("f%1.fits").arg(i)));
    MainWindow w;
    w.resize(900, 700);
    w.show();
    w.open(dir.filePath("f55.fits"));
    ASSERT_TRUE(settled(w));
    QTest::keyClick(&w, Qt::Key_T);
    auto& t = w.folder_panel().table();
    ASSERT_TRUE(wait_for([&] { return t.currentIndex().isValid(); }));
    EXPECT_EQ(t.currentIndex().row(), 55);
    EXPECT_TRUE(wait_for([&] { return t.viewport()->rect().contains(t.visualRect(t.currentIndex()).center()); }, 3000));
}

TEST_F(Viewer, ExportsFromTheMenuAndClosesOnceTheyAreDone) {
    write_stars(dir, "frame.one.fits", 1200, 900);
    MainWindow w;
    w.show();
    w.open(dir.filePath("frame.one.fits"));
    ASSERT_TRUE(settled(w));
    // Accept the save dialog as soon as it is up, with the name it proposes.
    QTimer accept;
    QObject::connect(&accept, &QTimer::timeout, [] {
        if (QDialog* d = qobject_cast<QFileDialog*>(QApplication::activeModalWidget())) d->accept();
    });
    accept.start(20);
    for (QAction* a : w.findChildren<QAction*>())
        if (a->text().startsWith("TIFF")) a->trigger();
    accept.stop();
    w.close();   // the export may still be running
    EXPECT_TRUE(wait_for([&] { return !w.isVisible(); }));
    const Tiff t(dir.filePath("frame.one.tif"));
    EXPECT_EQ(t.samples.size(), 1200u * 900);
}

// ---- Command line ----------------------------------------------------------

TEST_F(Viewer, CommandLineChecksAndExportsWithoutADisplay) {
    const QString in = dir.filePath("été [Ha].fits");
    ASSERT_TRUE(QFile::rename(write_stars(dir, "plain.fits"), in));
    auto env = QProcessEnvironment::systemEnvironment();
    for (const char* v : {"DISPLAY", "WAYLAND_DISPLAY", "QT_QPA_PLATFORM"}) env.remove(v);
    env.insert("LC_ALL", "fr_FR.UTF-8");
    const auto run = [&](const QStringList& args, QString* text = nullptr) {
        QProcess p;
        p.setProcessEnvironment(env);
        p.start(NUXSTELLAR_PATH, args);
        if (!p.waitForFinished(60000) || p.exitStatus() != QProcess::NormalExit) return -1;
        if (text) *text = QString::fromUtf8(p.readAllStandardOutput());
        return p.exitCode();
    };
    QString text;
    ASSERT_EQ(run({"--check", in}, &text), 0);
    EXPECT_TRUE(text.startsWith("OK 200x120")) << text.toStdString();
    EXPECT_FALSE(text.contains(',')) << text.toStdString();
    for (const char* f : {"jpg", "png", "tif", "fits"}) {
        const QString out = dir.filePath(QStringLiteral("out.") + f);
        EXPECT_EQ(run({"--export", f, in, out, "--rot", "90"}), 0) << f;
        EXPECT_GT(QFileInfo(out).size(), 1000) << f;
    }
    EXPECT_EQ(run({"--check", dir.filePath("missing.fits")}), 1);
    EXPECT_EQ(run({"--export", "gif", in, dir.filePath("out.gif")}), 1);
    EXPECT_EQ(run({"--export", "png", in, dir.filePath("x.png"), "--rot", "45"}), 1);
}

int main(int argc, char** argv) {
    ::testing::InitGoogleTest(&argc, argv);
    // Nothing here may touch the user's settings or measurements.
    QTemporaryDir home;
    qputenv("XDG_CONFIG_HOME", home.path().toUtf8());
    qputenv("WINSTELLAR_CACHE_DB", home.filePath("cache.db").toUtf8());
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs);   // so that tests can answer them
    QApplication app(argc, argv);
    QApplication::setOrganizationName("NuxStellar");
    QApplication::setApplicationName("NuxStellar");
    return RUN_ALL_TESTS();
}
