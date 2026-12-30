#include "modules/task/ui/annotation/editors/class_assignment_panel.h"
#include "modules/task/ui/annotation/shared/annotation_panels.h"

#include <QLabel>
#include <QListWidget>
#include <QMenu>
#include <QPushButton>
#include <QToolButton>
#include <QVBoxLayout>

namespace studio {

ClassAssignmentPanel::ClassAssignmentPanel(QWidget* parent, const QString& hint, const QString& empty_text,
                                           const QString& assign_text, bool fixed_classes) : QFrame(parent) {
    this->setObjectName("classificationClassesPanel");
    this->setMinimumWidth(0);
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(10, 10, 10, 10);
    auto* title = new QLabel(tr("CLASSES"), this);
    title->setProperty("eyebrow", true);
    auto* hint_label = new QLabel(hint, this);
    hint_label->setProperty("meta", true);
    hint_label->setWordWrap(true);
    empty_hint = new QLabel(empty_text, this);
    empty_hint->setProperty("inlineWarning", true);
    empty_hint->setWordWrap(true);
    classes = annotation_class_list(this, "classificationClassList");
    assign = new QPushButton(assign_text, this);
    assign->setObjectName("classificationAssignClassButton");
    assign->setProperty("primary", true);
    layout->addWidget(title);
    layout->addWidget(hint_label);
    layout->addWidget(empty_hint);
    layout->addWidget(classes, 1);
    if (fixed_classes) {
        empty_hint->hide();
        auto* clear = new QPushButton(tr("Clear annotation"), this);
        layout->addWidget(clear);
        layout->addWidget(assign);
        connect(clear, &QPushButton::clicked, this, [this] { assign_requested(-1); });
        connect(assign, &QPushButton::clicked, this, [this] { assign_requested(classes->currentRow()); });
        connect(classes, &QListWidget::currentRowChanged, this, [this](int row) { assign->setEnabled(row >= 0); });
        assign->setEnabled(false);
        return;
    }
    auto* add_class = new QPushButton(tr("Add class..."), this);
    add_class->setObjectName("classificationAddClassButton");
    auto* class_tools = new QHBoxLayout;
    QToolButton* move_up = annotation_icon_button(this, class_tools,
        "classificationMoveClassUpButton", "up", tr("Move class up"));
    QToolButton* move_down = annotation_icon_button(this, class_tools,
        "classificationMoveClassDownButton", "down", tr("Move class down"));
    QToolButton* remove_class = annotation_icon_button(this, class_tools,
        "classificationDeleteClassButton", "trash", tr("Delete class"));
    layout->addLayout(class_tools);
    layout->addWidget(add_class);
    const auto update_class_actions = [this, move_up, move_down, remove_class] {
        const int row = classes->currentRow();
        move_up->setEnabled(move_requested && row > 0);
        move_down->setEnabled(move_requested && row >= 0 && row + 1 < classes->count());
        remove_class->setEnabled(remove_requested && row >= 0);
    };
    connect(classes, &QListWidget::currentRowChanged, this, update_class_actions);
    update_class_actions();
    const auto move_class = [this](int direction) {
        const QListWidgetItem* item = classes->currentItem();
        if (item && move_requested) {
            move_requested(item->data(Qt::UserRole).toString().toStdString(), direction);
        }
    };
    connect(move_up, &QToolButton::clicked, this, [move_class] { move_class(-1); });
    connect(move_down, &QToolButton::clicked, this, [move_class] { move_class(1); });
    connect(remove_class, &QToolButton::clicked, this, [this] {
        const QListWidgetItem* item = classes->currentItem();
        if (!item || !remove_requested) {
            return;
        }
        remove_requested(item->data(Qt::UserRole).toString().toStdString());
    });
    layout->addWidget(assign);
    connect(add_class, &QPushButton::clicked, this, [this] {
        if (add_requested) {
            add_requested();
        }
    });
    connect(assign, &QPushButton::clicked, this, [this] {
        if (assign_requested) {
            assign_requested(classes->currentRow());
        }
    });
}

QMenu* ClassAssignmentPanel::append_class_actions(QMenu& menu, int current_label) {
    QMenu* class_menu = menu.addMenu(tr("Assign class"));
    for (int index = 0; index < classes->count(); ++index) {
        const QListWidgetItem* item = classes->item(index);
        QAction* action = class_menu->addAction(item->icon(), item->text());
        action->setCheckable(true);
        action->setChecked(current_label == index);
        connect(action, &QAction::triggered, this, [this, index] { assign_requested(index); });
    }
    return class_menu;
}

} // namespace studio
