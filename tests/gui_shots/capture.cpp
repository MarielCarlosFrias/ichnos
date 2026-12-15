// Offline screenshot harness for the GUI audit (development tool only).
#include <QApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QCheckBox>
#include <QPushButton>
#include <QTimer>
#include <QWidget>

#include "ichnos/gui/main_window.hpp"

#include <chrono>
#include <cstdio>

using namespace ichnos;

static void pump(int ms) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
    while (std::chrono::steady_clock::now() < deadline) {
        qApp->processEvents();
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
}

static void shot(QWidget* w, const QString& path) {
    w->repaint();
    pump(50);
    QPixmap px = w->grab();
    px.save(path);
    std::printf("saved %s (%dx%d)\n", qPrintable(path), px.width(), px.height());
}

static QPushButton* find_button(QWidget* root, const QString& text) {
    for (QPushButton* b : root->findChildren<QPushButton*>()) {
        if (b->text() == text) return b;
    }
    return nullptr;
}

int main(int argc, char** argv) {
    QApplication app(argc, argv);
    const QString out_dir = argc > 1 ? QString(argv[1]) : ".";
    QDir().mkpath(out_dir);

    gui::MainWindow win;
    win.resize(1280, 820);
    win.show();
    pump(200);

    // 1. Welcome screen (dark theme default)
    shot(&win, out_dir + "/01-welcome-dark.png");

    // 2. Load the real cursor image into the vectorize workspace and wait for the trace
    QElapsedTimer flow; flow.start();
    const auto t_open = flow.elapsed();
    win.open_raster_for_trace(std::filesystem::path("tests/data/cursor_ai.jpg"));
    const auto t_loaded = flow.elapsed();
    for (int i = 0; i < 400 && win.trace_panel()->is_running(); ++i) pump(25);
    const auto t_preview = flow.elapsed();
    pump(300);
    shot(&win, out_dir + "/02-vectorize-workspace.png");

    // 3. Apply to editor (simulate the Apply button)
    // Difference mode and palette chips (phase 6 features)
    for (QCheckBox* cb : win.findChildren<QCheckBox*>()) {
        if (cb->text().contains("difference")) { cb->setChecked(true); }
    }
    pump(300);
    shot(&win, out_dir + "/02b-vectorize-difference.png");
    for (QCheckBox* cb : win.findChildren<QCheckBox*>()) {
        if (cb->text().contains("difference")) { cb->setChecked(false); }
    }
    pump(200);

    if (QPushButton* apply = find_button(&win, "Apply to Editor")) {
        apply->click();
        pump(500);
    }
    const auto t_apply = flow.elapsed();
    std::printf("FLOW open->panel=%dms panel->preview=%dms preview->applied=%dms total_clicks=2\n",
                t_loaded - t_open, t_preview - t_loaded, t_apply - t_preview);
    shot(&win, out_dir + "/03-editor.png");

    // 4. Toggle theme to light and shoot the editor
    for (QAction* a : win.findChildren<QAction*>()) {
        if (a->text().contains("Theme")) { a->trigger(); break; }
    }
    pump(300);
    shot(&win, out_dir + "/04-editor-light.png");

    // 5. Open a rich SVG (color trace output) to exercise layers/properties
    win.open_svg_file(std::filesystem::path("docs/audit/baseline/cursor_ai-color.svg"));
    pump(300);
    shot(&win, out_dir + "/05-editor-color-svg.png");
    return 0;
}
