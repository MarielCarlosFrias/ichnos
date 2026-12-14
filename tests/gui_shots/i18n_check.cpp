// Verifies translations actually load in the GUI build (Fase 0 regression check).
#include <QApplication>
#include <QLocale>
#include <QTranslator>
#include <cstdio>

int main(int argc, char** argv) {
    QApplication app(argc, argv);
    const QString lang = (argc > 1) ? QString(argv[1]) : QLocale::system().name();
    QTranslator translator;
    const bool ok = translator.load("ichnos_" + lang, QString(argv[0]).section('/', 0, -2) + "/i18n");
    if (ok) { app.installTranslator(&translator); }
    std::printf("%s: %s\n", qPrintable(lang), ok ? "loaded" : "NOT-FOUND");
    return ok ? 0 : 2;
}
