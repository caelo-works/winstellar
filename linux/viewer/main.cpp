#include "headless.h"
#include "main_window.h"
#include "theme.h"

#include <QApplication>
#include <QIcon>

#include <cstring>

int main(int argc, char** argv) {
    // Decided before any QApplication exists: without a display that one aborts.
    if (argc > 1 && (!std::strcmp(argv[1], "--check") || !std::strcmp(argv[1], "--export") ||
                     !std::strcmp(argv[1], "--version"))) {
        QCoreApplication app(argc, argv);
        return nux::run_headless(app.arguments());
    }

    QApplication app(argc, argv);
    QApplication::setOrganizationName(QStringLiteral("NuxStellar"));
    QApplication::setApplicationName(QStringLiteral("NuxStellar"));
    // Ties the window to its launcher: icon and grouping in the task bar.
    QGuiApplication::setDesktopFileName(QStringLiteral("works.caelo.NuxStellar"));
    QApplication::setWindowIcon(QIcon(QStringLiteral(":/nuxstellar.png")));
    nux::theme::apply(app);

    nux::MainWindow window;
    window.show();
    const QStringList args = app.arguments();
    if (args.size() > 1) window.open(args[1]);
    return app.exec();
}
