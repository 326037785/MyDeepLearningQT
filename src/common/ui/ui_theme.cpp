#include "common/ui/ui_theme.h"

#include <QApplication>
#include <QFile>
#include <QResource>

// Reference the resource object explicitly when linking the static Studio library.
static void initialize_theme_resources() {
    Q_INIT_RESOURCE(studio_theme);
}

namespace studio {

void apply_ui_theme(QApplication& application) {
    if (application.property("studioThemeApplied").toBool()) {
        return;
    }
    initialize_theme_resources();

    // Preserve the cascade: general rules precede task-specific overrides.
    QString theme;
    for (const char* name : {"base", "workflow", "controls", "workspace", "annotation", "results"}) {
        QFile file(QStringLiteral(":/studio/styles/%1.qss").arg(QString::fromLatin1(name)));
        if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
            qWarning("Cannot load Studio stylesheet %s: %s", qPrintable(file.fileName()),
                     qPrintable(file.errorString()));
            return;
        }
        theme += QString::fromUtf8(file.readAll());
        theme += QLatin1Char('\n');
    }
    application.setStyleSheet(theme);
    application.setProperty("studioThemeApplied", true);
}

} // namespace studio
