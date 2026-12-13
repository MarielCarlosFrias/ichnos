#include <QApplication>

#include "ichnos/gui/main_window.hpp"
#include "test_framework.hpp"

using namespace ichnos::gui;
using namespace ichnos::core;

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

int main(int argc, char* argv[]) {
    QApplication app(argc, argv);
    return ichnos::test::run_all();
}
