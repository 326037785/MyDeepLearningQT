#include "modules/task/ui/annotation/shared/annotation_panels.h"

#include "common/ui/icon_provider.h"

#include <QHBoxLayout>
#include <QHeaderView>
#include <QIcon>
#include <QPixmap>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QTableWidget>
#include <QTabWidget>
#include <QToolButton>
#include <QVBoxLayout>

namespace studio {

QToolButton* annotation_icon_button(QWidget* parent, QHBoxLayout* layout,
                                    const char* name, const char* icon,
                                    const QString& description) {
    QToolButton* button = new QToolButton(parent);
    button->setObjectName(QString::fromLatin1(name));
    IconProvider::configure(button, QString::fromLatin1(icon), description);
    layout->addWidget(button);
    return button;
}

QIcon annotation_class_icon(const QColor& color) {
    QPixmap image(14, 14);
    image.fill(color);
    return QIcon(image);
}

QListWidget* annotation_class_list(QWidget* parent, const char* name) {
    QListWidget* list = new QListWidget(parent);
    list->setObjectName(QString::fromLatin1(name));
    list->setAccessibleName(QObject::tr("Annotation classes"));
    list->setIconSize(QSize(14, 14));
    return list;
}

AnnotationResultPage annotation_results_page(
    QTabWidget* tabs,
    const char* page_name,
    const char* details_name,
    const char* metrics_name,
    const char* matrix_name)
{
    QWidget* panel = new QWidget(tabs);
    panel->setObjectName(QString::fromLatin1(page_name));
    QVBoxLayout* layout = new QVBoxLayout(panel);
    layout->setContentsMargins(8, 8, 8, 8);
    layout->setSpacing(6);
    AnnotationResultPage result;
    result.page = panel;
    result.details = new QLabel(QObject::tr("No inference result for this image."), panel);
    result.details->setObjectName(QString::fromLatin1(details_name));
    result.details->setWordWrap(true);
    result.details->setTextInteractionFlags(Qt::TextSelectableByMouse);
    layout->addWidget(result.details);
    if (metrics_name) {
        result.metrics = new QLabel(panel);
        result.metrics->setObjectName(QString::fromLatin1(metrics_name));
        result.metrics->setWordWrap(true);
        result.metrics->setTextInteractionFlags(Qt::TextSelectableByMouse);
        layout->addWidget(result.metrics);
    }
    if (matrix_name) {
        result.matrix = new QTableWidget(panel);
        result.matrix->setObjectName(QString::fromLatin1(matrix_name));
        result.matrix->setEditTriggers(QAbstractItemView::NoEditTriggers);
        result.matrix->setSelectionMode(QAbstractItemView::NoSelection);
        result.matrix->setCornerButtonEnabled(false);
        result.matrix->setWordWrap(false);
        result.matrix->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
        result.matrix->verticalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
        result.matrix->hide();
        layout->addWidget(result.matrix, 1);
    }
    layout->addStretch();
    tabs->addTab(panel, QObject::tr("Results"));
    return result;
}

QString prompt_annotation_class_name(QWidget* parent, const QString& title,
                                     const QString& previous) {
    bool accepted = false;
    const QString name = QInputDialog::getText(parent, title, QObject::tr("Class name"),
        QLineEdit::Normal, previous, &accepted).trimmed();
    return accepted ? name : QString{};
}

} // namespace studio
