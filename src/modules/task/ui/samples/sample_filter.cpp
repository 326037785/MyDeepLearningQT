#include "modules/task/ui/samples/sample_filter.h"
#include "modules/task/application/task_workspace_service.h"

#include <QHBoxLayout>
#include <QMenu>
#include <QMouseEvent>
#include <QToolButton>
#include <QVBoxLayout>

namespace studio {

namespace {
// Keep the menu open while the user checks several values.
class FilterMenu final : public QMenu {
public:
    using QMenu::QMenu;

protected:
    void mouseReleaseEvent(QMouseEvent* event) override {
        QAction* option = actionAt(event->pos());
        if (event->button() == Qt::LeftButton && option && option->isCheckable()) {
            option->trigger();
            return;
        }
        QMenu::mouseReleaseEvent(event);
    }
};
} // namespace

SampleFilter::SampleFilter(QWidget* parent) : QWidget(parent) {
    QVBoxLayout* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(4);
    QHBoxLayout* layout = new QHBoxLayout;
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(4);
    root->addLayout(layout);
    splits_ = new QToolButton(this);
    classes_ = new QToolButton(this);
    for (QToolButton* button : {splits_, classes_}) {
        button->setPopupMode(QToolButton::InstantPopup);
        button->setMenu(new FilterMenu(button));
        button->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        button->setFixedHeight(24);
        layout->addWidget(button);
    }
    bind(nullptr, nullptr);
}

void SampleFilter::bind(TaskWorkspaceService* service, SampleFilterState* state) {
    service_ = service;
    state_ = state ? state : &local_;
    splits_->menu()->clear();
    add_option(splits_, tr("All splits"), {});
    add_option(splits_, tr("Train"), "train");
    add_option(splits_, tr("Validation"), "validation");
    add_option(splits_, tr("Test"), "test");
    refresh_classes();
}

void SampleFilter::add_option(QToolButton* button, const QString& text, const QString& id) {
    QAction* action = button->menu()->addAction(text);
    action->setData(id);
    if (button == splits_ && !id.isEmpty()) {
        action->setObjectName("sampleSplit_" + id);
    }
    action->setCheckable(!id.isEmpty());
    const bool split = button == splits_;
    action->setChecked((split ? state_->splits : state_->classes).contains(id));
    connect(action, &QAction::triggered, this, [this, button, id, split](bool checked) {
        QSet<QString>& selected = split ? state_->splits : state_->classes;
        const QSet<QString> previous = selected;
        if (id.isEmpty()) {
            selected.clear();
        } else if (checked) {
            selected.insert(id);
        } else {
            selected.remove(id);
        }
        if (before_change && !before_change()) {
            selected = previous;
        }
        for (QAction* option : button->menu()->actions()) {
            option->setChecked(selected.contains(option->data().toString()));
        }
        update_titles();
        if (selected != previous && changed) {
            changed();
        }
    });
}

void SampleFilter::refresh_classes() {
    classes_->menu()->clear();
    add_option(classes_, tr("All classes"), {});
    if (service_ && service_->source_node_id() != 0) {
        const auto& classes = service_->binding().classes;
        QSet<QString> valid;
        for (size_t i = service_->task().task == "sg" ? 1 : 0; i < classes.size(); ++i) {
            const QString id = QString::fromStdString(classes[i].id);
            valid.insert(id);
            add_option(classes_, QString::fromStdString(classes[i].name), id);
        }
        state_->classes.intersect(valid);
    }
    update_titles();
}

void SampleFilter::update_titles() {
    labels_.clear();
    if (service_ && !state_->classes.isEmpty()) {
        const auto& classes = service_->binding().classes;
        for (int i = 0; i < static_cast<int>(classes.size()); ++i) {
            if (state_->classes.contains(QString::fromStdString(classes[i].id))) {
                labels_.insert(i);
            }
        }
    }
    splits_->setText(state_->splits.isEmpty() ? tr("All splits") : tr("Split (%1)").arg(state_->splits.size()));
    classes_->setText(state_->classes.isEmpty() ? tr("All classes") : tr("Class (%1)").arg(state_->classes.size()));
}

bool SampleFilter::active() const {
    return !state_->splits.isEmpty() || !state_->classes.isEmpty();
}

bool SampleFilter::matches(const TaskSampleBinding& sample) const {
    if (!state_->splits.isEmpty() && !state_->splits.contains(
            QString::fromStdString(sample.split == "unassigned" ? "test" : sample.split))) {
        return false;
    }
    if (state_->classes.isEmpty()) {
        return true;
    }
    if (sample.annotation_state != "annotated" || !service_) {
        return false;
    }
    const std::string& task = service_->task().task;
    if (task == "cls") {
        return labels_.contains(sample.class_label);
    }
    if (task == "od") {
        for (const auto& box : sample.bbox_comps) {
            if (labels_.contains(box.class_label)) {
                return true;
            }
        }
    } else {
        for (const auto& region : sample.regions) {
            for (const auto& run : region.vRun) {
                if (run.label > 0 && labels_.contains(run.label)) {
                    return true;
                }
            }
        }
    }
    return false;
}
} // namespace studio
