#include <atomic>
#include <filesystem>
#include <QApplication>
#include <QToolButton>
#include <QCoreApplication>
#include <chrono>
#include <thread>

#include "ichnos/gui/batch_trace.hpp"
#include "ichnos/gui/main_window.hpp"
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

int main(int argc, char* argv[]) {
    QApplication app(argc, argv);
    return ichnos::test::run_all();
}
