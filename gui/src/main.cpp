#include <QApplication>

#include "ichnos/gui/main_window.hpp"

int main(int argc, char* argv[]) {
    QApplication app(argc, argv);
    app.setApplicationName("Ichnos");
    app.setApplicationVersion("0.1.0");
    app.setOrganizationName("Ichnos");

    ichnos::gui::MainWindow window;
    window.show();
    return app.exec();
}
