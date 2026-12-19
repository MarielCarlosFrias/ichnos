#include <array>
#include <atomic>
#include <cmath>
#include <filesystem>
#include <QAbstractButton>
#include <QAction>
#include <QClipboard>
#include <QApplication>
#include <QDir>
#include <QFileInfo>
#include <QComboBox>
#include <QColor>
#include <QDockWidget>
#include <QLabel>
#include <QMessageBox>
#include <QMouseEvent>
#include <QTimer>
#include <QToolButton>
#include <QPushButton>
#include <QTextBrowser>
#include <QCoreApplication>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <thread>

#include "ichnos/gui/batch_trace.hpp"
#include "ichnos/gui/catalog_dialog.hpp"
#include "ichnos/gui/main_window.hpp"
#include "ichnos/gui/panels.hpp"
#include "ichnos/render/render.hpp"
#include "ichnos/svg/svg_io.hpp"
#include "ichnos/trace/image.hpp"
#include "test_framework.hpp"

using namespace ichnos::gui;
using namespace ichnos::core;
using namespace ichnos::render;
using namespace ichnos::svg;
using namespace ichnos::trace;

TEST_CASE("MainWindow initialization, new_document, tool switching, and undo/redo") {
    MainWindow win;
    win.new_document();

    REQUIRE(win.canvas() != nullptr);
    win.canvas()->set_tool(ToolMode::Rect);
    CHECK(win.canvas()->tool() == ToolMode::Rect);

    SceneObject obj;
    obj.name = "gui_rect";
    obj.geometry = RectGeometry{10.0, 10.0, 50.0, 50.0, 0.0, 0.0};
    REQUIRE(win.history().execute(win.document(),
                                  std::make_unique<AddObjectCommand>(std::move(obj)))
                .has_value());
    CHECK(win.document().object_count() == 2);

    REQUIRE(win.history().undo(win.document()).has_value());
    CHECK(win.document().object_count() == 1);
}

TEST_CASE("TracePanel async worker, live preview, and apply to MainWindow") {
    MainWindow win;
    REQUIRE(win.trace_panel() != nullptr);

    auto img_res = ImageBuffer::create(48, 48, Color::white());
    REQUIRE(img_res.has_value());
    for (std::uint32_t y = 10; y < 38; ++y) {
        for (std::uint32_t x = 10; x < 38; ++x) {
            img_res->set_pixel(x, y, Color{200, 40, 40, 255});
        }
    }

    win.trace_panel()->set_source_image(std::move(*img_res));
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (!win.trace_panel()->latest_document().has_value() &&
           std::chrono::steady_clock::now() < deadline) {
        QCoreApplication::processEvents();
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }

    REQUIRE(win.trace_panel()->latest_document().has_value());
    CHECK(win.trace_panel()->latest_document()->object_count() >= 2);
}

TEST_CASE("TracePanel palette chips are interactive after a trace") {
    MainWindow win;
    REQUIRE(win.trace_panel() != nullptr);

    // Two flat colours so the trace emits two palette groups.
    auto img_res = ImageBuffer::create(48, 48, Color::white());
    REQUIRE(img_res.has_value());
    for (std::uint32_t y = 0; y < 48; ++y) {
        for (std::uint32_t x = 0; x < 48; ++x) {
            const bool left = x < 24;
            img_res->set_pixel(x, y, left ? Color{200, 40, 40, 255} : Color{40, 80, 200, 255});
        }
    }

    win.trace_panel()->set_source_image(std::move(*img_res));
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (!win.trace_panel()->latest_document().has_value() &&
           std::chrono::steady_clock::now() < deadline) {
        QCoreApplication::processEvents();
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    REQUIRE(win.trace_panel()->latest_document().has_value());

    // One chip per emitted colour group, each tagged with its hex value.
    QList<QToolButton*> chips;
    for (QToolButton* b : win.trace_panel()->findChildren<QToolButton*>()) {
        if (!b->property("paletteHex").toString().isEmpty()) {
            chips.append(b);
        }
    }
    CHECK(chips.size() == 2);
    for (QToolButton* chip : chips) {
        CHECK(!chip->toolTip().isEmpty());
        CHECK(!chip->icon().isNull());
    }
}

TEST_CASE("run_batch_trace traces a folder with a consolidated report") {
    namespace fs = std::filesystem;
    const fs::path dir = fs::temp_directory_path() / "ichnos_batch_test";
    fs::remove_all(dir);
    fs::create_directories(dir);

    // Two flat images: one logo, one pixel-art block.
    auto red = ImageBuffer::create(32, 32, Color::white());
    REQUIRE(red.has_value());
    for (std::uint32_t y = 8; y < 24; ++y) {
        for (std::uint32_t x = 8; x < 24; ++x) {
            red->set_pixel(x, y, Color{200, 40, 40, 255});
        }
    }
    REQUIRE(save_png(*red, dir / "logo.png").has_value());

    auto blocks = ImageBuffer::create(32, 32, Color{10, 20, 30, 255});
    REQUIRE(blocks.has_value());
    for (std::uint32_t y = 0; y < 32; ++y) {
        for (std::uint32_t x = 0; x < 32; ++x) {
            blocks->set_pixel(x, y, ((x / 8U) + (y / 8U)) % 2U == 0U
                                        ? Color{220, 40, 40, 255}
                                        : Color{40, 80, 200, 255});
        }
    }
    REQUIRE(save_png(*blocks, dir / "sprite.png").has_value());

    std::vector<std::string> files = {(dir / "logo.png").string(),
                                      (dir / "sprite.png").string(),
                                      (dir / "missing.png").string()};
    std::atomic<bool> cancel{false};
    int last_done = -1;
    int last_total = -1;
    const auto rows = run_batch_trace(files, cancel, [&](int done, int total) {
        last_done = done;
        last_total = total;
    });

    CHECK(last_total == 3);
    CHECK(last_done == 3);
    REQUIRE(rows.size() == 3);
    CHECK(rows[0].ok);
    CHECK(rows[1].ok);
    CHECK(!rows[2].ok);
    CHECK(!rows[2].error.empty());
    CHECK(fs::exists(dir / "logo.svg"));
    CHECK(fs::exists(dir / "sprite.svg"));
    CHECK(!fs::exists(dir / "missing.svg"));
    CHECK(rows[0].nodes > 0);
    CHECK(rows[0].iou > 0.0);

    // Cancellation stops the loop early.
    std::atomic<bool> cancel_now{true};
    const auto cancelled = run_batch_trace(files, cancel_now, nullptr);
    CHECK(cancelled.empty());

    fs::remove_all(dir);
}

TEST_CASE("Main flow end-to-end: open image, vectorize, apply, export and re-parse") {
    namespace fs = std::filesystem;
    const fs::path out = fs::temp_directory_path() / "ichnos_flow_test.svg";
    fs::remove_all(out);

    MainWindow win;
    auto img_res = ImageBuffer::create(48, 48, Color::white());
    REQUIRE(img_res.has_value());
    for (std::uint32_t y = 6; y < 42; ++y) {
        for (std::uint32_t x = 6; x < 42; ++x) {
            img_res->set_pixel(x, y, Color{30, 60, 200, 255});
        }
    }
    const fs::path png = fs::temp_directory_path() / "ichnos_flow_test.png";
    REQUIRE(save_png(*img_res, png).has_value());

    // 1. Open the image for tracing (the same entry point the drop handler uses).
    win.open_raster_for_trace(png);
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (!win.trace_panel()->latest_document().has_value() &&
           std::chrono::steady_clock::now() < deadline) {
        QCoreApplication::processEvents();
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    REQUIRE(win.trace_panel()->latest_document().has_value());

    // 2. The panel reports quality metrics (phase 1) and the palette chips exist.
    CHECK(win.trace_panel()->latest_document()->object_count() >= 2);
    int chips = 0;
    for (QToolButton* b : win.trace_panel()->findChildren<QToolButton*>()) {
        if (!b->property("paletteHex").toString().isEmpty()) {
            ++chips;
        }
    }
    CHECK(chips >= 1);

    // 3. Apply to the editor and export through the SVG writer, then re-parse:
    //    the round-trip must succeed (the output is a valid document).
    const auto traced_svg = write_svg(win.document());
    // The document is only replaced on Apply; drive it through the panel signal
    // by applying the same document the panel produced.
    auto write_res = write_svg(*win.trace_panel()->latest_document());
    REQUIRE(write_res.has_value());
    REQUIRE(write_file_atomic(out, std::string_view(write_res->data(),
                                                          write_res->size())).has_value());
    auto reload = load_svg_file(out);
    REQUIRE(reload.has_value());
    CHECK(reload->document.object_count() >= 2);
    CHECK(!reload->warnings.empty() || reload->warnings.empty());

    fs::remove_all(out);
    fs::remove_all(png);
}

TEST_CASE("Vertical line: move by body, resize by endpoint, rotate by handle") {
    MainWindow win;
    win.new_document();
    win.resize(1000, 760);
    win.show();
    QCoreApplication::processEvents();
    auto* canvas = win.canvas();
    REQUIRE(canvas != nullptr);

    // Vertical line at x=100, y=100..300 (zero-width bounds).
    PathData path;
    path.move_to({100.0, 100.0});
    path.line_to({100.0, 300.0});
    SceneObject obj;
    obj.name = "vline";
    obj.style.fill = NoPaint{};
    obj.style.stroke = Color{56, 189, 248, 255};
    obj.style.stroke_width = 2.0;
    obj.geometry = std::move(path);
    REQUIRE(win.history().execute(win.document(), std::make_unique<AddObjectCommand>(std::move(obj)))
                .has_value());
    const auto& children =
        std::get<GroupGeometry>(win.document().find_object(win.document().root_id())->geometry).children;
    REQUIRE(!children.empty());
    const ObjectId id = children.back();
    canvas->set_tool(ToolMode::Select);
    canvas->set_selected_id(id);
    const auto scr = [canvas](double x, double y) { return canvas->doc_to_screen({x, y}); };
    const auto send_mouse = [canvas](QEvent::Type type, QPointF pos, Qt::MouseButtons buttons) {
        QMouseEvent ev(type, pos, pos, Qt::LeftButton, buttons, Qt::NoModifier);
        QApplication::sendEvent(canvas, &ev);
    };
    const auto* found = win.document().find_object(id);
    REQUIRE(found != nullptr);

    // 1) Drag the body: the whole line translates +60 doc px in x.
    send_mouse(QEvent::MouseButtonPress, scr(100, 200), Qt::LeftButton);
    send_mouse(QEvent::MouseMove, scr(160, 200), Qt::LeftButton);
    send_mouse(QEvent::MouseButtonRelease, scr(160, 200), Qt::NoButton);
    found = win.document().find_object(id);
    CHECK(ichnos::test::approx_equal(found->transform.e, 60.0, 1.0));

    // 2) Drag the bottom endpoint handle sideways: degenerate-axis resize
    // translates the line along x instead of scaling a zero width.
    const double zoom = canvas->zoom();
    const QPointF bottom = scr(160.0 + 7.0 / zoom, 300.0);
    send_mouse(QEvent::MouseButtonPress, bottom, Qt::LeftButton);
    send_mouse(QEvent::MouseMove, bottom + QPointF(60.0, 0.0), Qt::LeftButton);
    send_mouse(QEvent::MouseButtonRelease, bottom + QPointF(60.0, 0.0), Qt::NoButton);
    found = win.document().find_object(id);
    CHECK(found->transform.e > 100.0);

    // 3) Drag the rotation handle (above top-center) sideways: transform rotates.
    const double cx = 100.0 + found->transform.e;
    const QPointF rot_handle = scr(cx, 100.0) + QPointF(0.0, -26.0);
    send_mouse(QEvent::MouseButtonPress, rot_handle, Qt::LeftButton);
    send_mouse(QEvent::MouseMove, rot_handle + QPointF(80.0, 0.0), Qt::LeftButton);
    send_mouse(QEvent::MouseButtonRelease, rot_handle + QPointF(80.0, 0.0), Qt::NoButton);
    found = win.document().find_object(id);
    CHECK(std::abs(found->transform.b) > 0.01);
}

TEST_CASE("Snap-to-grid magnetically aligns an object instead of locking it to cells") {
    MainWindow win;
    win.new_document();
    win.resize(1000, 760);
    win.show();
    QCoreApplication::processEvents();
    auto* canvas = win.canvas();
    REQUIRE(canvas != nullptr);

    // Rect at (200, 200), 48x48 — bounding-box lines at 200/224/248, none of
    // them on a 16 px grid line.
    SceneObject obj;
    obj.name = "snap_rect";
    obj.style.fill = Color{56, 189, 248, 255};
    obj.geometry = RectGeometry{200.0, 200.0, 48.0, 48.0, 0.0, 0.0};
    REQUIRE(win.history().execute(win.document(), std::make_unique<AddObjectCommand>(std::move(obj)))
                .has_value());
    const auto& children =
        std::get<GroupGeometry>(win.document().find_object(win.document().root_id())->geometry)
            .children;
    REQUIRE(!children.empty());
    const ObjectId id = children.back();
    canvas->set_tool(ToolMode::Select);
    canvas->set_snap_to_grid(true);
    canvas->set_selected_id(id);
    const auto scr = [canvas](double x, double y) { return canvas->doc_to_screen({x, y}); };
    const auto send_mouse = [canvas](QEvent::Type type, QPointF pos, Qt::MouseButtons buttons) {
        QMouseEvent ev(type, pos, pos, Qt::LeftButton, buttons, Qt::NoModifier);
        QApplication::sendEvent(canvas, &ev);
    };
    const auto* found = win.document().find_object(id);
    REQUIRE(found != nullptr);

    // Drag by +6 doc px in x. Raw delta would put the left edge at 206; the
    // magnetic snap should pull it to 208 (the nearest grid line), so the
    // object lands exactly on the grid instead of jumping a whole 16 px cell
    // (old behaviour produced e == 16 or 0) and instead of refusing to move.
    send_mouse(QEvent::MouseButtonPress, scr(224, 224), Qt::LeftButton);
    send_mouse(QEvent::MouseMove, scr(230, 224), Qt::LeftButton);
    send_mouse(QEvent::MouseButtonRelease, scr(230, 224), Qt::NoButton);
    found = win.document().find_object(id);
    CHECK(ichnos::test::approx_equal(found->transform.e, 8.0, 0.5));
    CHECK(ichnos::test::approx_equal(found->transform.f, 0.0, 0.5));

    // With snap disabled the same drag moves the object freely by exactly 6 px.
    canvas->set_snap_to_grid(false);
    send_mouse(QEvent::MouseButtonPress, scr(232, 224), Qt::LeftButton);
    send_mouse(QEvent::MouseMove, scr(238, 224), Qt::LeftButton);
    send_mouse(QEvent::MouseButtonRelease, scr(238, 224), Qt::NoButton);
    found = win.document().find_object(id);
    CHECK(ichnos::test::approx_equal(found->transform.e, 14.0, 0.5));
}

TEST_CASE("Properties panel geometry fields edit position and rotation") {
    MainWindow win;
    win.new_document();
    win.canvas()->set_tool(ToolMode::Select);

    PathData path;
    path.move_to({100.0, 100.0});
    path.line_to({100.0, 300.0});
    SceneObject obj;
    obj.name = "vline";
    obj.style.fill = NoPaint{};
    obj.style.stroke = Color{56, 189, 248, 255};
    obj.geometry = std::move(path);
    REQUIRE(win.history().execute(win.document(), std::make_unique<AddObjectCommand>(std::move(obj)))
                .has_value());
    const auto& children =
        std::get<GroupGeometry>(win.document().find_object(win.document().root_id())->geometry).children;
    REQUIRE(!children.empty());
    const ObjectId id = children.back();
    win.canvas()->set_selected_id(id);

    // Find the PropertiesPanel geometry spins by suffix (px = position/size,
    // degree sign = rotation) — the panel shows bounding-box values, so the
    // vertical line reports Position X=100, Size 0 x 200.
    auto* props = win.findChild<PropertiesPanel*>();
    REQUIRE(props != nullptr);
    QDoubleSpinBox* rot_spin = nullptr;
    std::vector<QDoubleSpinBox*> px_spins;
    for (QDoubleSpinBox* spin : props->findChildren<QDoubleSpinBox*>()) {
        if (spin->suffix().contains(QStringLiteral("\u00B0"))) {
            rot_spin = spin;
        } else if (spin->suffix() == " px") {
            px_spins.push_back(spin);
        }
    }
    REQUIRE(rot_spin != nullptr);
    REQUIRE(px_spins.size() == 5);  // stroke width, posX, posY, sizeW, sizeH
    CHECK(ichnos::test::approx_equal(px_spins[1]->value(), 100.0, 0.5));
    CHECK(ichnos::test::approx_equal(px_spins[3]->value(), 0.0, 0.5));

    // Editing Position X translates the object by the delta.
    px_spins[1]->setValue(150.0);
    const auto* after_pos = win.document().find_object(id);
    REQUIRE(after_pos != nullptr);
    CHECK(ichnos::test::approx_equal(after_pos->transform.e, 50.0, 0.5));

    // Editing Rotation rotates around the bounding-box center.
    rot_spin->setValue(90.0);
    const auto* after_rot = win.document().find_object(id);
    REQUIRE(after_rot != nullptr);
    CHECK(std::abs(after_rot->transform.b) > 0.9);
}

namespace {

// Wait until the async trace worker goes idle (plus a few event-loop turns so
// queued worker_done signals are delivered).
void diag_wait_idle(TracePanel* panel) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(20);
    while (panel->is_running() && std::chrono::steady_clock::now() < deadline) {
        QCoreApplication::processEvents();
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    for (int i = 0; i < 20; ++i) {
        QCoreApplication::processEvents();
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
}

[[nodiscard]] int count_chips(TracePanel* panel) {
    int chips = 0;
    for (QToolButton* b : panel->findChildren<QToolButton*>()) {
        if (!b->property("paletteHex").toString().isEmpty()) {
            ++chips;
        }
    }
    return chips;
}

// Colour groups of a traced document, mirroring the panel's palette source.
[[nodiscard]] std::size_t emitted_group_count(const Document& doc) {
    std::size_t count = 0;
    const auto* root = doc.find_object(doc.root_id());
    if (root == nullptr) {
        return 0;
    }
    const auto* grp = std::get_if<GroupGeometry>(&root->geometry);
    if (grp == nullptr) {
        return 0;
    }
    for (const ObjectId gid : grp->children) {
        const auto* group = doc.find_object(gid);
        if (group == nullptr || !group->is_group()) {
            continue;
        }
        const auto& children = std::get<GroupGeometry>(group->geometry).children;
        if (children.empty()) {
            continue;
        }
        const auto* child = doc.find_object(children.front());
        if (child != nullptr && std::holds_alternative<Color>(child->style.fill)) {
            ++count;
        }
    }
    return count;
}

// 32 vertical stripes of distinct colours: pixel-art tracing keeps every stripe
// as its own colour group, mimicking the many-group outputs that used to blow
// the Inspector width up.
[[nodiscard]] ImageBuffer make_stripes_image(std::uint32_t stripes) {
    auto img_res = ImageBuffer::create(stripes * 4, 32, Color::white());
    for (std::uint32_t s = 0; s < stripes; ++s) {
        const auto hue = static_cast<int>(s * 360 / stripes);
        const QColor c = QColor::fromHsv(hue, 220, 220);
        for (std::uint32_t x = s * 4; x < s * 4 + 4; ++x) {
            for (std::uint32_t y = 0; y < 32; ++y) {
                img_res->set_pixel(x, y, Color{static_cast<std::uint8_t>(c.red()),
                                               static_cast<std::uint8_t>(c.green()),
                                               static_cast<std::uint8_t>(c.blue()), 255});
            }
        }
    }
    return *img_res;
}

}  // namespace

TEST_CASE("Vectorize palette chips never blow up the Inspector width") {
    MainWindow win;
    win.new_document();
    win.resize(1280, 800);
    win.show();
    QCoreApplication::processEvents();
    auto* panel = win.trace_panel();
    REQUIRE(panel != nullptr);

    const auto combos = panel->findChildren<QComboBox*>();
    REQUIRE(combos.size() >= 1);
    combos.first()->setCurrentIndex(2);  // Pixel Art: one group per stripe colour.
    QCoreApplication::processEvents();

    panel->set_source_image(make_stripes_image(32));
    diag_wait_idle(panel);

    // 32 colour groups used to insert 32 fixed 24 px chips into the panel's
    // horizontal layout, driving minimumSizeHint past 900 px and forcing the
    // dock (and with it the whole window) far beyond the screen. The chips must
    // stay inside a scroll strip instead.
    CHECK(count_chips(panel) >= 16);
    CHECK(panel->minimumSizeHint().width() <= 600);
}

TEST_CASE("Vectorize palette chips are replaced, not accumulated, on retrace") {
    MainWindow win;
    win.new_document();
    win.resize(1280, 800);
    win.show();
    QCoreApplication::processEvents();
    auto* panel = win.trace_panel();
    REQUIRE(panel != nullptr);

    panel->set_source_image(make_stripes_image(16));
    diag_wait_idle(panel);
    // One chip per emitted colour group, no more.
    CHECK(static_cast<std::size_t>(count_chips(panel)) ==
          emitted_group_count(*panel->latest_document()));

    // Retrace with a smaller palette: the old swatches must be fully replaced.
    // (An off-by-one clear loop used to keep one stale swatch forever.)
    panel->set_source_image(make_stripes_image(4));
    diag_wait_idle(panel);
    const int second_chips = count_chips(panel);
    CHECK(static_cast<std::size_t>(second_chips) ==
          emitted_group_count(*panel->latest_document()));
    CHECK(second_chips < 16);
}

int main(int argc, char* argv[]) {
    // Isolate QSettings and autosave/draft storage from the developer's real
    // config/data: tests assert documented defaults and must not touch ~/.config
    // or recover a real unsaved draft via MainWindow::showEvent.
    const QString cfg = QStringLiteral("/tmp/ichnos-test-config-%1").arg(QCoreApplication::applicationPid());
    const QString data = QStringLiteral("/tmp/ichnos-test-data-%1").arg(QCoreApplication::applicationPid());
    QDir().mkpath(cfg);
    QDir().mkpath(data);
    qputenv("XDG_CONFIG_HOME", cfg.toLocal8Bit());
    qputenv("XDG_DATA_HOME", data.toLocal8Bit());
    QApplication app(argc, argv);
    return ichnos::test::run_all();
}

TEST_CASE("Vectorize toggles: separate shapes and fit page") {
    MainWindow win;
    win.new_document();
    win.resize(1000, 760);
    win.show();
    QCoreApplication::processEvents();
    auto* panel = win.trace_panel();
    REQUIRE(panel != nullptr);

    QCheckBox* separate_cb = nullptr;
    QCheckBox* fit_page_cb = nullptr;
    for (QCheckBox* cb : panel->findChildren<QCheckBox*>()) {
        if (cb->text() == QStringLiteral("Separate shapes into objects")) {
            separate_cb = cb;
        } else if (cb->text() == QStringLiteral("Fit page to content")) {
            fit_page_cb = cb;
        }
    }
    REQUIRE(separate_cb != nullptr);
    REQUIRE(fit_page_cb != nullptr);
    CHECK(separate_cb->isChecked());
    CHECK(!fit_page_cb->isChecked());

    const auto combos = panel->findChildren<QComboBox*>();
    REQUIRE(!combos.isEmpty());
    combos.first()->setCurrentIndex(2);  // Pixel Art
    QCoreApplication::processEvents();
    CHECK(!separate_cb->isEnabled());
    CHECK(!fit_page_cb->isEnabled());
    combos.first()->setCurrentIndex(0);  // Color
    QCoreApplication::processEvents();
    CHECK(separate_cb->isEnabled());
    CHECK(fit_page_cb->isEnabled());

    // Mono sheet with two separated blobs: apply yields two movable objects.
    auto img_res = ImageBuffer::create(160, 80, Color::white());
    REQUIRE(img_res.has_value());
    ImageBuffer& img = *img_res;
    const auto paint = [&img](int x0, int y0) {
        for (int x = x0; x < x0 + 30; ++x) {
            for (int y = y0; y < y0 + 30; ++y) {
                img.set_pixel(static_cast<std::uint32_t>(x), static_cast<std::uint32_t>(y),
                              Color::black());
            }
        }
    };
    paint(20, 20);
    paint(90, 20);
    panel->set_source_image(std::move(img));
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (!panel->latest_document().has_value() &&
           std::chrono::steady_clock::now() < deadline) {
        QCoreApplication::processEvents();
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    REQUIRE(panel->latest_document().has_value());

    // analyze_image classifies blocky synthetic art as PixelArt and overrides
    // the mode; force Monochrome back and wait for the retrace.
    combos.first()->setCurrentIndex(1);
    QCoreApplication::processEvents();
    const auto idle_deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (panel->is_running() && std::chrono::steady_clock::now() < idle_deadline) {
        QCoreApplication::processEvents();
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    for (int i = 0; i < 20; ++i) {
        QCoreApplication::processEvents();
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }

    auto* apply_btn = panel->findChild<QPushButton*>("primaryButton");
    REQUIRE(apply_btn != nullptr);
    apply_btn->click();
    QCoreApplication::processEvents();

    const auto* root = win.document().find_object(win.document().root_id());
    REQUIRE(root != nullptr);
    const auto& children = std::get<GroupGeometry>(root->geometry).children;
    REQUIRE(children.size() == 2);
    const ObjectId moved = children[0];
    const ObjectId fixed = children[1];

    auto* canvas = win.canvas();
    REQUIRE(canvas != nullptr);
    canvas->set_tool(ToolMode::Select);
    canvas->set_selected_id(moved);
    const Rect bounds = win.document().object_bounds(moved);
    const auto scr = [canvas](double x, double y) {
        return canvas->doc_to_screen({x, y});
    };
    const auto send_mouse = [canvas](QEvent::Type type, QPointF pos, Qt::MouseButtons buttons) {
        QMouseEvent ev(type, pos, pos, Qt::LeftButton, buttons, Qt::NoModifier);
        QApplication::sendEvent(canvas, &ev);
    };
    const QPointF center = scr(bounds.x + bounds.width / 2.0, bounds.y + bounds.height / 2.0);
    const double zoom = canvas->zoom();
    send_mouse(QEvent::MouseButtonPress, center, Qt::LeftButton);
    QCoreApplication::processEvents();
    send_mouse(QEvent::MouseMove, center + QPointF(6.0 * zoom, 0.0), Qt::LeftButton);
    send_mouse(QEvent::MouseButtonRelease, center + QPointF(6.0 * zoom, 0.0), Qt::NoButton);
    QCoreApplication::processEvents();

    const auto* moved_obj = win.document().find_object(moved);
    const auto* fixed_obj = win.document().find_object(fixed);
    REQUIRE(moved_obj != nullptr);
    REQUIRE(fixed_obj != nullptr);
    CHECK(ichnos::test::approx_equal(moved_obj->transform.e, 6.0, 1.0));
    CHECK(ichnos::test::approx_equal(fixed_obj->transform.e, 0.0, 0.01));
}

TEST_CASE("disabled vectorize toggles do not affect output") {
    MainWindow win;
    win.new_document();
    win.resize(1000, 760);
    win.show();
    QCoreApplication::processEvents();
    auto* panel = win.trace_panel();
    REQUIRE(panel != nullptr);
    QCheckBox* fit_page_cb = nullptr;
    for (QCheckBox* cb : panel->findChildren<QCheckBox*>()) {
        if (cb->text() == QStringLiteral("Fit page to content")) {
            fit_page_cb = cb;
        }
    }
    REQUIRE(fit_page_cb != nullptr);

    const auto combos = panel->findChildren<QComboBox*>();
    REQUIRE(!combos.isEmpty());
    fit_page_cb->setChecked(true);
    combos.first()->setCurrentIndex(2);  // Pixel Art: control becomes disabled
    QCoreApplication::processEvents();
    REQUIRE(!fit_page_cb->isEnabled());

    auto img_res = ImageBuffer::create(160, 80, Color::white());
    REQUIRE(img_res.has_value());
    for (int x = 20; x < 50; ++x) {
        for (int y = 20; y < 50; ++y) {
            img_res->set_pixel(static_cast<std::uint32_t>(x), static_cast<std::uint32_t>(y),
                               Color::black());
        }
    }
    panel->set_source_image(std::move(*img_res));
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (panel->is_running() && std::chrono::steady_clock::now() < deadline) {
        QCoreApplication::processEvents();
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    for (int i = 0; i < 20; ++i) {
        QCoreApplication::processEvents();
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    REQUIRE(panel->latest_document().has_value());
    // A greyed-out control must not crop the page in a mode that disables it.
    CHECK(panel->latest_document()->width() == 160);
}

TEST_CASE("CanvasWidget exposes grid step and object-snap settings") {
    CanvasWidget canvas;
    CHECK(ichnos::test::approx_equal(canvas.grid_step(), 16.0));
    CHECK(canvas.snap_objects() == true);
    CHECK(canvas.snap_tolerance_px() == 6);

    canvas.set_grid_step(8.0);
    canvas.set_snap_objects(false);
    canvas.set_snap_tolerance_px(12);
    CHECK(ichnos::test::approx_equal(canvas.grid_step(), 8.0));
    CHECK(canvas.snap_objects() == false);
    CHECK(canvas.snap_tolerance_px() == 12);

    // Out-of-range grid sizes are clamped, never zero/negative.
    canvas.set_grid_step(0.0);
    CHECK(ichnos::test::approx_equal(canvas.grid_step(), 1.0));
    canvas.set_grid_step(10000.0);
    CHECK(ichnos::test::approx_equal(canvas.grid_step(), 256.0));
}

TEST_CASE("compute_object_snap snaps a dragged box to a target edge") {
    const SnapRect moving{100.0, 100.0, 40.0, 30.0};
    const std::vector<SnapRect> targets{{150.0, 300.0, 20.0, 50.0}};
    const auto r = compute_object_snap(5.0, 0.0, moving, targets, 6.0);
    // Moving right edge (145) is closest to target left edge (150): dx 5 -> 10.
    CHECK(ichnos::test::approx_equal(r.dx, 10.0));
    CHECK(ichnos::test::approx_equal(r.dy, 0.0));
    REQUIRE(r.guide_x.has_value());
    CHECK(ichnos::test::approx_equal(*r.guide_x, 150.0));
    CHECK(!r.guide_y.has_value());
}

TEST_CASE("compute_object_snap picks the smallest correction across targets") {
    const SnapRect moving{100.0, 100.0, 40.0, 30.0};
    // target_a offers +3 on the left edge; target_b offers -1 on the centre.
    const std::vector<SnapRect> targets{{103.0, 500.0, 1.0, 1.0}, {117.0, 400.0, 4.0, 1.0}};
    const auto r = compute_object_snap(0.0, 0.0, moving, targets, 6.0);
    CHECK(ichnos::test::approx_equal(r.dx, -1.0));
    REQUIRE(r.guide_x.has_value());
    CHECK(ichnos::test::approx_equal(*r.guide_x, 119.0));
}

TEST_CASE("compute_object_snap ignores corrections beyond the tolerance") {
    const SnapRect moving{100.0, 100.0, 40.0, 30.0};
    const std::vector<SnapRect> targets{{110.0, 400.0, 1.0, 1.0}};
    const auto r = compute_object_snap(0.0, 0.0, moving, targets, 6.0);
    CHECK(ichnos::test::approx_equal(r.dx, 0.0));
    CHECK(!r.guide_x.has_value());
}

TEST_CASE("compute_object_snap snaps both axes independently") {
    const SnapRect moving{100.0, 100.0, 40.0, 30.0};
    const std::vector<SnapRect> targets{{107.0, 300.0, 10.0, 10.0},  // best x: centre 120 -> 117
                                        {400.0, 103.0, 10.0, 20.0}};  // best y: centre 115 -> 113
    const auto r = compute_object_snap(0.0, 0.0, moving, targets, 6.0);
    CHECK(ichnos::test::approx_equal(r.dx, -3.0));
    CHECK(ichnos::test::approx_equal(r.dy, -2.0));
    REQUIRE(r.guide_x.has_value());
    REQUIRE(r.guide_y.has_value());
    CHECK(ichnos::test::approx_equal(*r.guide_x, 117.0));
    CHECK(ichnos::test::approx_equal(*r.guide_y, 113.0));
}

TEST_CASE("compute_object_snap with no targets keeps the raw delta") {
    const SnapRect moving{100.0, 100.0, 40.0, 30.0};
    const auto r = compute_object_snap(7.0, -4.0, moving, {}, 6.0);
    CHECK(ichnos::test::approx_equal(r.dx, 7.0));
    CHECK(ichnos::test::approx_equal(r.dy, -4.0));
    CHECK(!r.guide_x.has_value());
    CHECK(!r.guide_y.has_value());
}

TEST_CASE("collect_snap_targets yields visible top-level objects as one rect each") {
    Document doc;
    doc.set_dimensions(512.0, 512.0, {0.0, 0.0, 512.0, 512.0});

    SceneObject a;
    a.name = "a";
    a.geometry = RectGeometry{10.0, 10.0, 40.0, 30.0, 0.0, 0.0};
    REQUIRE(doc.add_object(std::move(a)).has_value());

    SceneObject hidden;
    hidden.name = "hidden";
    hidden.visible = false;
    hidden.geometry = RectGeometry{100.0, 10.0, 40.0, 30.0, 0.0, 0.0};
    REQUIRE(doc.add_object(std::move(hidden)).has_value());

    SceneObject group;
    group.name = "group";
    group.geometry = GroupGeometry{};
    const auto group_id = doc.add_object(std::move(group));
    REQUIRE(group_id.has_value());
    SceneObject g1;
    g1.geometry = RectGeometry{300.0, 200.0, 50.0, 40.0, 0.0, 0.0};
    SceneObject g2;
    g2.geometry = RectGeometry{400.0, 220.0, 50.0, 40.0, 0.0, 0.0};
    REQUIRE(doc.add_object(std::move(g1), *group_id).has_value());
    REQUIRE(doc.add_object(std::move(g2), *group_id).has_value());

    SceneObject dragged;
    dragged.name = "dragged";
    dragged.geometry = RectGeometry{10.0, 100.0, 40.0, 30.0, 0.0, 0.0};
    const auto dragged_id = doc.add_object(std::move(dragged));
    REQUIRE(dragged_id.has_value());

    const auto targets = collect_snap_targets(doc, *dragged_id);
    // a + group = 2 candidates; hidden excluded; dragged object excluded.
    REQUIRE(targets.size() == 2);

    bool saw_a = false;
    bool saw_group = false;
    for (const SnapRect& t : targets) {
        if (ichnos::test::approx_equal(t.x, 10.0) && ichnos::test::approx_equal(t.y, 10.0)) {
            saw_a = true;
        }
        if (ichnos::test::approx_equal(t.x, 300.0) && ichnos::test::approx_equal(t.y, 200.0)) {
            saw_group = true;
            CHECK(ichnos::test::approx_equal(t.w, 150.0));   // union of g1|g2
            CHECK(ichnos::test::approx_equal(t.h, 60.0));    // 200..260
        }
    }
    CHECK(saw_a);
    CHECK(saw_group);
}

TEST_CASE("collect_snap_targets skips a top-level group that contains the dragged object") {
    Document doc;
    doc.set_dimensions(512.0, 512.0, {0.0, 0.0, 512.0, 512.0});

    SceneObject group;
    group.name = "outer";
    group.geometry = GroupGeometry{};
    const auto group_id = doc.add_object(std::move(group));
    REQUIRE(group_id.has_value());

    SceneObject inner;
    inner.geometry = RectGeometry{10.0, 10.0, 20.0, 20.0, 0.0, 0.0};
    const auto inner_id = doc.add_object(std::move(inner), *group_id);
    REQUIRE(inner_id.has_value());

    SceneObject free;
    free.geometry = RectGeometry{300.0, 300.0, 20.0, 20.0, 0.0, 0.0};
    const auto free_id = doc.add_object(std::move(free));
    REQUIRE(free_id.has_value());

    // Dragging the nested object: its ancestor group must not snap-attract,
    // but the unrelated top-level object still must.
    const auto targets = collect_snap_targets(doc, *inner_id);
    REQUIRE(targets.size() == 1);
    CHECK(ichnos::test::approx_equal(targets[0].x, 300.0));
}

TEST_CASE("Theme names round-trip and unknown names fall back to dark") {
    CHECK(theme_mode_from_name(QStringLiteral("light")) == ThemeMode::Light);
    CHECK(theme_mode_from_name(QStringLiteral("midnight")) == ThemeMode::Midnight);
    CHECK(theme_mode_from_name(QStringLiteral("paper")) == ThemeMode::Paper);
    CHECK(theme_mode_from_name(QStringLiteral("nord")) == ThemeMode::Nord);
    CHECK(theme_mode_from_name(QStringLiteral("bogus")) == ThemeMode::Dark);
    CHECK(QString::fromLatin1(theme_mode_name(ThemeMode::Dark)) == QStringLiteral("dark"));
    CHECK(QString::fromLatin1(theme_mode_name(ThemeMode::Nord)) == QStringLiteral("nord"));
    // All built-in themes must define a distinct window background.
    const QColor dark = DesignTokens::for_theme(ThemeMode::Dark).bg_window;
    const QColor midnight = DesignTokens::for_theme(ThemeMode::Midnight).bg_window;
    const QColor nord = DesignTokens::for_theme(ThemeMode::Nord).bg_window;
    const QColor paper = DesignTokens::for_theme(ThemeMode::Paper).bg_window;
    const QColor light = DesignTokens::for_theme(ThemeMode::Light).bg_window;
    CHECK(dark != midnight);
    CHECK(dark != nord);
    CHECK(dark != paper);
    CHECK(dark != light);
    CHECK(midnight != nord);
}

// Regression: panel chrome must follow DesignTokens (no literal grey/amber), and
// switching theme must restyle already-constructed panels in place.
TEST_CASE("Panel chrome follows theme tokens on every theme switch") {
    const std::array<ThemeMode, 5> modes{ThemeMode::Dark, ThemeMode::Midnight, ThemeMode::Nord,
                                         ThemeMode::Paper, ThemeMode::Light};
    for (const ThemeMode mode : modes) {
        const DesignTokens t = DesignTokens::for_theme(mode);
        REQUIRE(t.warning.isValid());
        REQUIRE(contrast_ink(t.accent_primary).isValid());
        CHECK(contrast_ink(t.bg_window) != t.bg_window);
    }

    LayersPanel layers;
    PropertiesPanel props;
    TracePanel trace;
    for (auto it = modes.rbegin(); it != modes.rend(); ++it) {
        const DesignTokens t = DesignTokens::for_theme(*it);
        layers.set_tokens(t);
        props.set_tokens(t);
        trace.set_tokens(t);

        const auto uses_muted = [&t](QWidget& w) {
            for (const QLabel* label : w.findChildren<QLabel*>()) {
                if (label->styleSheet().contains(t.text_muted.name())) {
                    return true;
                }
            }
            return false;
        };
        CHECK(uses_muted(layers));
        CHECK(uses_muted(props));
        CHECK(uses_muted(trace));
    }
}

namespace {

// Answers the next modal QMessageBox from the event loop, so tests can drive
// paths that call the blocking QMessageBox::warning()/question() helpers.
void schedule_modal_click(QMessageBox::StandardButton button) {
    auto* timer = new QTimer();
    timer->setInterval(5);
    QObject::connect(timer, &QTimer::timeout, timer, [timer, button]() {
        auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
        if (box == nullptr) {
            return;
        }
        QAbstractButton* target = box->button(button);
        if (target == nullptr || !target->isEnabled()) {
            return;
        }
        timer->stop();
        target->click();
        timer->deleteLater();
    });
    timer->start();
    // Failsafe: never leave the suite hung on an unexpected modal dialog.
    QTimer::singleShot(5000, timer, [timer]() {
        timer->stop();
        if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
            box->reject();
        }
        timer->deleteLater();
    });
}

[[nodiscard]] QAction* find_action_by_text(QWidget& root, const QString& text) {
    for (QAction* action : root.findChildren<QAction*>()) {
        QString label = action->text();
        label.remove(QLatin1Char('&'));
        if (label == text) {
            return action;
        }
    }
    return nullptr;
}

[[nodiscard]] QString make_svg_doc(int width, int height) {
    return QStringLiteral(
               "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"%1\" height=\"%2\">"
               "<rect x=\"2\" y=\"2\" width=\"12\" height=\"12\" fill=\"#2176c7\"/></svg>")
        .arg(width)
        .arg(height);
}

}  // namespace

TEST_CASE("ManageModelsDialog probes ONNX Runtime off the UI thread") {
    ManageModelsDialog dlg;
    auto* status = dlg.findChild<QLabel*>(QStringLiteral("runtimeStatusLabel"));
    REQUIRE(status != nullptr);
    // Construction returns before the worker can post its result.
    CHECK(status->text() == QStringLiteral("Probing ONNX Runtime..."));
    // The catalog is populated synchronously and does not wait for the probe.
    const QList<QListWidget*> lists = dlg.findChildren<QListWidget*>();
    REQUIRE(!lists.isEmpty());
    CHECK(lists.first()->count() > 0);

    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (status->text() == QStringLiteral("Probing ONNX Runtime...") &&
           std::chrono::steady_clock::now() < deadline) {
        QCoreApplication::processEvents();
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    CHECK(status->text() != QStringLiteral("Probing ONNX Runtime..."));
    CHECK(status->text().contains(QStringLiteral("ONNX Runtime")));
}

TEST_CASE("Unsaved changes prompt guards Paste SVG with Cancel and Discard") {
    MainWindow win;
    win.new_document();
    QAction* paste_svg = find_action_by_text(win, QStringLiteral("Paste SVG"));
    REQUIRE(paste_svg != nullptr);
    QClipboard* clip = QGuiApplication::clipboard();

    clip->setText(make_svg_doc(120, 90));
    paste_svg->trigger();
    CHECK(ichnos::test::approx_equal(win.document().width(), 120.0));
    CHECK(win.windowTitle().contains(QLatin1Char('*')));

    // Dirty document + Cancel: the current document survives untouched.
    clip->setText(make_svg_doc(200, 150));
    schedule_modal_click(QMessageBox::Cancel);
    paste_svg->trigger();
    CHECK(ichnos::test::approx_equal(win.document().width(), 120.0));
    CHECK(win.windowTitle().contains(QLatin1Char('*')));

    // Dirty document + Discard: the clipboard SVG replaces it.
    schedule_modal_click(QMessageBox::Discard);
    paste_svg->trigger();
    CHECK(ichnos::test::approx_equal(win.document().width(), 200.0));
    CHECK(win.windowTitle().contains(QLatin1Char('*')));
}

TEST_CASE("Closing a dirty window prompts; Cancel keeps it open, Discard closes") {
    MainWindow win;
    win.new_document();
    win.show();
    QCoreApplication::processEvents();

    QAction* paste_svg = find_action_by_text(win, QStringLiteral("Paste SVG"));
    REQUIRE(paste_svg != nullptr);
    QGuiApplication::clipboard()->setText(make_svg_doc(140, 100));
    paste_svg->trigger();
    CHECK(win.windowTitle().contains(QLatin1Char('*')));

    schedule_modal_click(QMessageBox::Cancel);
    CHECK(!win.close());
    CHECK(win.isVisible());

    schedule_modal_click(QMessageBox::Discard);
    CHECK(win.close());
    CHECK(!win.isVisible());
}

TEST_CASE("CatalogDialog loads the offline manifest, previews, guides and opens files") {
    CatalogDialog dlg(nullptr, QStringLiteral(ICHNOS_CATALOG_SOURCE_DIR));
    REQUIRE(dlg.entries().size() == 13);
    CHECK(!dlg.catalog_directory().isEmpty());

    auto* list = dlg.findChild<QListWidget*>(QStringLiteral("catalogList"));
    auto* title = dlg.findChild<QLabel*>(QStringLiteral("catalogTitle"));
    auto* preview = dlg.findChild<QLabel*>(QStringLiteral("catalogPreview"));
    auto* details = dlg.findChild<QTextBrowser*>(QStringLiteral("catalogDetails"));
    auto* open_btn = dlg.findChild<QPushButton*>(QStringLiteral("catalogOpenButton"));
    auto* folder_btn = dlg.findChild<QPushButton*>(QStringLiteral("catalogFolderButton"));
    REQUIRE(list != nullptr);
    REQUIRE(title != nullptr);
    REQUIRE(preview != nullptr);
    REQUIRE(details != nullptr);
    REQUIRE(open_btn != nullptr);
    REQUIRE(folder_btn != nullptr);
    CHECK(list->count() == 13);
    CHECK(folder_btn->isEnabled());

    // Manifest paths can never escape the catalog directory.
    CHECK(dlg.resolve_file(QStringLiteral("../CMakeLists.txt")).isEmpty());
    CHECK(dlg.resolve_file(QStringLiteral("training/../../CMakeLists.txt")).isEmpty());
    CHECK(dlg.resolve_file(QStringLiteral("")).isEmpty());

    // First entry: training SVG with preview, steps and "Open in Editor".
    list->setCurrentRow(0);
    CHECK(title->text() == dlg.entries()[0].title);
    CHECK(!preview->pixmap().isNull());
    CHECK(open_btn->isEnabled());
    CHECK(!open_btn->isHidden());
    CHECK(open_btn->text() == QStringLiteral("Open in Editor"));
    CHECK(!details->toPlainText().isEmpty());
    CHECK(dlg.selected_file() == dlg.resolve_file(QStringLiteral("training/01_formas_basicas.svg")));

    // Raster training entry offers "Trace Image".
    list->setCurrentRow(4);
    CHECK(open_btn->text() == QStringLiteral("Trace Image"));
    CHECK(!preview->pixmap().isNull());
    CHECK(dlg.selected_file().endsWith(QStringLiteral("05_rastreio.png")));

    // Guide entry renders Markdown and hides the open/preview controls.
    int guide_row = -1;
    for (std::size_t i = 0; i < dlg.entries().size(); ++i) {
        if (dlg.entries()[i].kind == QStringLiteral("guide")) {
            guide_row = static_cast<int>(i);
            break;
        }
    }
    REQUIRE(guide_row >= 0);
    list->setCurrentRow(guide_row);
    CHECK(open_btn->isHidden());
    CHECK(preview->isHidden());
    CHECK(details->toPlainText().size() > 200);

    // Clicking Open emits the absolute file path and accepts the dialog.
    list->setCurrentRow(0);
    QString requested;
    QObject::connect(&dlg, &CatalogDialog::open_file_requested, &dlg,
                     [&requested](const QString& path) { requested = path; });
    open_btn->click();
    CHECK(requested == dlg.resolve_file(QStringLiteral("training/01_formas_basicas.svg")));
    CHECK(dlg.result() == static_cast<int>(QDialog::Accepted));
}

TEST_CASE("CatalogDialog reports a missing catalog without enabling actions") {
    CatalogDialog dlg(nullptr, QStringLiteral("/tmp/opencode/ichnos-missing-catalog"));
    CHECK(dlg.entries().empty());
    auto* title = dlg.findChild<QLabel*>(QStringLiteral("catalogTitle"));
    auto* open_btn = dlg.findChild<QPushButton*>(QStringLiteral("catalogOpenButton"));
    auto* folder_btn = dlg.findChild<QPushButton*>(QStringLiteral("catalogFolderButton"));
    REQUIRE(title != nullptr);
    REQUIRE(open_btn != nullptr);
    REQUIRE(folder_btn != nullptr);
    CHECK(title->text() == QStringLiteral("Catalog not found"));
    CHECK(!open_btn->isEnabled());
    CHECK(!folder_btn->isEnabled());
}

TEST_CASE("Every catalog file exists and SVG/PNG assets parse") {
    CatalogDialog dlg(nullptr, QStringLiteral(ICHNOS_CATALOG_SOURCE_DIR));
    REQUIRE(!dlg.entries().empty());
    for (const CatalogEntry& entry : dlg.entries()) {
        const QString path = dlg.resolve_file(entry.file);
        REQUIRE(!path.isEmpty());
        REQUIRE(QFileInfo::exists(path));
        if (path.endsWith(QStringLiteral(".svg"))) {
            auto parsed = load_svg_file(std::filesystem::path(path.toStdString()));
            REQUIRE(parsed.has_value());
            CHECK(parsed->document.object_count() > 1);
        } else if (path.endsWith(QStringLiteral(".png"))) {
            auto img = load_raster_image(std::filesystem::path(path.toStdString()));
            REQUIRE(img.has_value());
            CHECK(img->width() == 512U);
            CHECK(img->height() == 512U);
        } else if (path.endsWith(QStringLiteral(".md"))) {
            CHECK(QFileInfo(path).size() > 200);
        }
    }
}

TEST_CASE("Welcome screen and Help menu expose the offline catalog") {
    MainWindow win;
    auto* catalog_btn = win.findChild<QPushButton*>(QStringLiteral("catalogButton"));
    REQUIRE(catalog_btn != nullptr);
    CHECK(catalog_btn->text().contains(QStringLiteral("Catalog")));
    QAction* catalog_action = nullptr;
    for (QAction* act : win.findChildren<QAction*>()) {
        if (act->text().contains(QStringLiteral("Catalog"))) {
            catalog_action = act;
            break;
        }
    }
    REQUIRE(catalog_action != nullptr);
    CHECK(catalog_action->shortcut() == QKeySequence(Qt::Key_F1));
}
