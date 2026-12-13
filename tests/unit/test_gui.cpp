#include <QApplication>
#include <QCoreApplication>
#include <chrono>
#include <thread>

#include "ichnos/gui/main_window.hpp"
#include "ichnos/trace/image.hpp"
#include "test_framework.hpp"

using namespace ichnos::gui;
using namespace ichnos::core;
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

int main(int argc, char* argv[]) {
    QApplication app(argc, argv);
    return ichnos::test::run_all();
}
