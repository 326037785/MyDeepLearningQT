#include "common/ui/ui_theme.h"
#include "common/ui/selection_controls.h"

#include <QApplication>
#include <QFile>
#include <QFontDatabase>
#include <QResource>

// Reference the resource object explicitly when linking the static Studio library.
static void initialize_theme_resources() {
    Q_INIT_RESOURCE(studio_theme);
}

namespace studio {

QFont studio_ui_font(const QString& language) {
    const QStringList installed = QFontDatabase().families();
    const bool chinese = language == "zh_CN";
    const QStringList preferred_fonts = chinese
        ? QStringList{"Microsoft YaHei UI", "Microsoft YaHei", "Segoe UI", "Noto Sans"}
        : QStringList{"Segoe UI Variable Text", "Segoe UI", "Microsoft YaHei UI", "Noto Sans"};
    for (const QString& preferred : preferred_fonts) {
        if (!installed.contains(preferred, Qt::CaseInsensitive)) {
            continue;
        }
        QFont font(preferred);
        font.setPointSizeF(8.5);
        font.setStyleStrategy(QFont::PreferAntialias);
        return font;
    }
    QFont font = QFontDatabase::systemFont(QFontDatabase::GeneralFont);
    font.setPointSizeF(8.5);
    return font;
}

void apply_ui_theme(QApplication& application) {
    if (application.property("studioThemeApplied").toBool()) {
        return;
    }
    initialize_theme_resources();

    // Preserve the cascade: general rules precede task-specific overrides.
    QString theme;
    for (const char* name : {"base", "workflow", "controls", "selection", "input", "workspace", "annotation", "results"}) {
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
    install_selection_controls(application);
    application.setProperty("studioThemeApplied", true);
}

} // namespace studio
