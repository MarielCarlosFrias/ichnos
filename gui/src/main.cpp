#include <QApplication>
#include <QLibraryInfo>
#include <QLocale>
#include <QTranslator>

#include "ichnos/gui/main_window.hpp"

int main(int argc, char* argv[]) {
    QApplication app(argc, argv);
    app.setApplicationName("Ichnos");
    app.setApplicationVersion("1.0.0");
    app.setOrganizationName("Ichnos");

    QTranslator translator;
    const QString lang = QLocale::system().name();
    if (translator.load("ichnos_" + lang, QApplication::applicationDirPath() + "/i18n") ||
        translator.load("ichnos_" + lang, "/usr/share/ichnos/i18n")) {
        app.installTranslator(&translator);
    }

    ichnos::gui::MainWindow window;
    window.show();
    return app.exec();
}
