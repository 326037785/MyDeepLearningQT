#pragma once

#include <QString>

class QWidget;
class QIcon;
class QColor;
class QHBoxLayout;
class QLabel;
class QListWidget;
class QTableWidget;
class QTabWidget;
class QToolButton;

namespace studio {

struct AnnotationResultPage {
    QWidget* page = nullptr;
    QLabel* details = nullptr;
    QLabel* metrics = nullptr;
    QTableWidget* matrix = nullptr;
};

QToolButton* annotation_icon_button(QWidget* parent, QHBoxLayout* layout,
                                    const char* name, const char* icon,
                                    const QString& description);
QIcon annotation_class_icon(const QColor& color);
QListWidget* annotation_class_list(QWidget* parent, const char* name);
AnnotationResultPage annotation_results_page(
    QTabWidget* tabs,
    const char* page_name,
    const char* details_name,
    const char* metrics_name = nullptr,
    const char* matrix_name = nullptr);
QString prompt_annotation_class_name(QWidget* parent, const QString& title,
                                     const QString& previous = {});

} // namespace studio
