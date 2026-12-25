#pragma once

class QApplication;
class QFont;
class QString;

namespace studio {

QFont studio_ui_font(const QString& language);

void apply_ui_theme(QApplication& application);

} // namespace studio
