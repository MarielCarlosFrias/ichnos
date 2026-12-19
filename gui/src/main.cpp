#include <QApplication>
#include <QLibraryInfo>
#include <QLocale>
#include <QTranslator>

#include "ichnos/gui/main_window.hpp"
#include "ichnos/gui/settings.hpp"

#ifndef ICHNOS_VERSION
#define ICHNOS_VERSION "0.0.0"
#endif

int main(int argc, char* argv[]) {
    QApplication app(argc, argv);
    app.setApplicationName("Ichnos");
    app.setApplicationVersion(ICHNOS_VERSION);
    app.setOrganizationName("Ichnos");

    QTranslator translator;
    const QString preferred = ichnos::gui::load_preferences().language;
    const QString lang = preferred == QStringLiteral("system") ? QLocale::system().name() : preferred;
    const QString app_dir = QCoreApplication::applicationDirPath();
    // Look next to the executable first (build tree), then in the relocatable
    // install layouts (prefix/bin + prefix/share/ichnos, macOS Contents/Resources)
    // and finally the system-wide directory.
    const QStringList i18n_dirs{
        app_dir + QStringLiteral("/i18n"),
        app_dir + QStringLiteral("/../share/ichnos/i18n"),
        app_dir + QStringLiteral("/../Resources/i18n"),
        QStringLiteral("/usr/share/ichnos/i18n"),
    };
    for (const QString& dir : i18n_dirs) {
        if (translator.load(QStringLiteral("ichnos_") + lang, dir)) {
            app.installTranslator(&translator);
            break;
        }
    }

    ichnos::gui::MainWindow window;
    window.show();
    return app.exec();
}
