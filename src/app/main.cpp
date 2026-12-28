#include "app/main_window.h"
#include "developer/component_gallery.h"
#include "common/ui/ui_theme.h"
#include "modules/settings/application/ui_language.h"

#include <QApplication>
#include <QIcon>
#include <QFont>
#include <QTranslator>
#include <QtGlobal>

int main(int argc, char* argv[]) {
    // An inherited platform plugin path makes Qt 5 scan every DLL beside Studio twice.
    qunsetenv("QT_QPA_PLATFORM_PLUGIN_PATH");

    QApplication::setHighDpiScaleFactorRoundingPolicy(Qt::HighDpiScaleFactorRoundingPolicy::PassThrough);
    QApplication::setAttribute(Qt::AA_EnableHighDpiScaling);
    QApplication::setAttribute(Qt::AA_UseHighDpiPixmaps);
    QApplication app(argc, argv);
    app.setWindowIcon(QIcon(":/studio/studio.ico"));
    QTranslator qt_translator;
    QTranslator studio_translator;
    studio::install_ui_language(app, qt_translator, studio_translator);
    // Opt-in, process-local developer mode; do not construct the product shell.
    if (app.arguments().contains(QStringLiteral("--component-gallery"))) {
        QApplication::setFont(studio::studio_ui_font(studio::ui_language()));
        studio::apply_ui_theme(app);
        studio::ComponentGallery gallery;
        gallery.show();
        return app.exec();
    }
    studio::MainWindow window;
    window.show();
    return app.exec();
}
