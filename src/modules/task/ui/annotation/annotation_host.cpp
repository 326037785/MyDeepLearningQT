#include "modules/task/ui/annotation/annotation_host.h"
#include "modules/task/application/task_dataset_binding.h"
#include "modules/task/application/task_workspace_service.h"
#include "modules/task/ui/annotation/tools/roi_editor.h"
#include "modules/task/ui/annotation/shared/annotation_class_dialog.h"
#include "modules/task/ui/annotation/shared/annotation_panels.h"
#include "modules/task/ui/samples/sample_browser.h"
#include "modules/task/presentation/sample_presentation.h"
#include "modules/task/ui/models/project_model_browser.h"
#include "common/ui/ui_metrics.h"

#include <QComboBox>
#include <QColorDialog>
#include <QEvent>
#include <QListWidget>
#include <QMessageBox>
#include <QMouseEvent>
#include <QSet>
#include <QSignalBlocker>
#include <QStyle>
#include <QStyleOptionViewItem>
#include <QTabWidget>
#include <QVBoxLayout>

#include <algorithm>
#include <memory>
#include <stdexcept>

namespace studio {

namespace {

class ClickPositionFilter final : public QObject {
public:
    ClickPositionFilter(QObject* parent, std::shared_ptr<QPoint> position)
        : QObject(parent), position_(std::move(position)) {}

protected:
    bool eventFilter(QObject* watched, QEvent* event) override {
        if (event->type() == QEvent::MouseButtonPress ||
            event->type() == QEvent::MouseButtonDblClick ||
            event->type() == QEvent::MouseButtonRelease) {
            auto* mouse = static_cast<QMouseEvent*>(event);
            if (mouse->button() == Qt::LeftButton) {
                *position_ = mouse->pos();
            }
        }
        return QObject::eventFilter(watched, event);
    }

private:
    std::shared_ptr<QPoint> position_;
};

} // namespace

AnnotationHost::AnnotationHost(QWidget* parent) : QWidget(parent) {
    setObjectName("taskAnnotationPage");
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(ThemeTokens::Space2, ThemeTokens::Space1,
                               ThemeTokens::Space2, ThemeTokens::Space2);
    layout->setSpacing(0);
}

void AnnotationHost::clear() {
    service_ = nullptr;
    spec_ = nullptr;
    models_ = nullptr;
    weight_branch_ = nullptr;
    auto* widget = editor_.widget;
    editor_ = {};
    delete widget;
}

void AnnotationHost::bind(TaskWorkspaceService& service, SampleFilterState& filter) {
    clear();
    spec_ = find_task_annotation(service.task().task);
    if (!spec_ || !spec_->create) {
        return;
    }
    service_ = &service;
    auto assign_sample_split = [this](
        const std::vector<std::string>& sample_ids, const std::string& split) {
        if (!service_ || !confirm_transition()) {
            return;
        }
        try {
            service_->set_sample_splits(sample_ids, split);
        } catch (const std::exception& error) {
            QMessageBox::warning(this, tr("Cannot apply split"), QString::fromUtf8(error.what()));
            return;
        }
        changed();
        if (status) {
            status(QObject::tr("Assigned %1 sample(s) to %2.").arg(sample_ids.size()).arg(split_label(split)));
        }
    };
    editor_ = spec_->create(this, {service, changed, reload, status,
                                   [this] { return choose_annotation_class(); }, assign_sample_split});
    layout()->addWidget(editor_.widget);
    if (auto* editor = editor_.roi) {
        editor->binding = [this]() -> TaskDatasetBinding* {
            return service_ ? &service_->binding() : nullptr;
        };
        editor->committed = [this] { changed(); };
    }
    if (editor_.classes) {
        connect_classes(editor_.classes);
    }
    build_models_tab();
    browser()->enable_annotation_actions(service.task().task != "ad");
    browser()->bind_filter(&service, &filter);
    browser()->filter()->before_change = [this] { return confirm_transition(); };
}

void AnnotationHost::connect_classes(QListWidget* list) {
    const std::shared_ptr<bool> current_before_press = std::make_shared<bool>(true);
    const std::shared_ptr<bool> pressed_current_class = std::make_shared<bool>(false);
    const std::shared_ptr<QPoint> last_click_position = std::make_shared<QPoint>();
    list->viewport()->installEventFilter(
        new ClickPositionFilter(list->viewport(), last_click_position));
    connect(list, &QListWidget::currentItemChanged, this,
            [current_before_press](QListWidgetItem* current, QListWidgetItem*) {
        // Mouse presses change the current item before Qt updates the selection.
        *current_before_press = !current || current->isSelected();
    });
    connect(list, &QListWidget::itemPressed, this,
            [current_before_press, pressed_current_class](QListWidgetItem*) {
        *pressed_current_class = *current_before_press;
        *current_before_press = true;
    });
    const auto class_clicked = [this, list, pressed_current_class,
                                last_click_position](QListWidgetItem* item, bool double_click) {
        if (!service_ || !item) {
            return;
        }
        QStyleOptionViewItem option;
        option.initFrom(list);
        option.rect = list->visualItemRect(item);
        option.decorationSize = list->iconSize();
        option.features = QStyleOptionViewItem::HasDecoration | QStyleOptionViewItem::HasDisplay;
        option.text = item->text();
        if (item->flags().testFlag(Qt::ItemIsUserCheckable)) {
            option.features |= QStyleOptionViewItem::HasCheckIndicator;
            option.checkState = item->checkState();
        }
        const QRect color_rect = list->style()->subElementRect(
            QStyle::SE_ItemViewItemDecoration, &option, list);
        const QPoint clicked_position = *last_click_position;
        if (!color_rect.contains(clicked_position)) {
            const QRect check_rect = list->style()->subElementRect(
                QStyle::SE_ItemViewItemCheckIndicator, &option, list);
            const bool selectable_class = list->row(item) != editor_.deselect_row;
            if ((double_click || *pressed_current_class) && selectable_class &&
                item == list->currentItem() &&
                !check_rect.contains(clicked_position)) {
                list->setCurrentRow(editor_.deselect_row);
            }
            return;
        }
        if (double_click) {
            return;
        }
        const std::string id = item->data(Qt::UserRole).toString().toStdString();
        const AnnotationClass* schema = find_annotation_class(service_->binding(), id);
        if (!schema) {
            return;
        }
        const QColor previous(QString::fromStdString(schema->color));
        const QColor selected = QColorDialog::getColor(previous, this, tr("Choose class color"),
                                                        QColorDialog::DontUseNativeDialog);
        if (!selected.isValid() || selected == previous || !service_) {
            return;
        }
        service_->set_class_color(id, selected.name().toStdString());
        {
            const QSignalBlocker blocker(list);
            item->setIcon(annotation_class_icon(selected));
        }
        if (editor_.color_changed) {
            editor_.color_changed(id);
        }
        prediction_changed();
        changed();
    };
    connect(list, &QListWidget::itemClicked, this,
            [class_clicked](QListWidgetItem* item) { class_clicked(item, false); });
    connect(list, &QListWidget::itemDoubleClicked, this,
            [class_clicked](QListWidgetItem* item) { class_clicked(item, true); });
}

void AnnotationHost::build_models_tab() {
    auto* tab = new QWidget(editor_.inspector);
    QVBoxLayout* models_layout = new QVBoxLayout(tab);
    models_layout->setContentsMargins(8, 8, 8, 8);
    models_ = new ProjectModelBrowser(tab);
    models_->setObjectName("annotationProjectModelBrowser");
    models_->set_management_actions_enabled(false);
    models_->set_detail_visible(false);
    models_->selection_changed = [this](const QString& model_id) {
        if (service_) {
            service_->select_inference_model(model_id);
        }
    };
    models_->weight_branch_selection_changed = [this](const QString& model_id, const QString& weight_id) {
        if (!service_) {
            return;
        }
        if (weight_id.isEmpty()) {
            service_->select_inference_model(model_id);
        } else {
            service_->select_inference_result(model_id, weight_id);
        }
    };
    models_->set_weight_selection_mode(true);
    models_layout->addWidget(models_, 1);
    weight_branch_ = new QComboBox(tab);
    weight_branch_->setObjectName("annotationWeightBranch");
    weight_branch_->setAccessibleName(tr("Weight branch"));
    weight_branch_->setPlaceholderText(tr("No model selected"));
    weight_branch_->setEnabled(false);
    models_layout->addWidget(weight_branch_);
    connect(weight_branch_, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int index) {
        if (service_ && index >= 0) {
            service_->select_inference_result(service_->selected_model_id(),
                weight_branch_->itemData(index).toString());
        }
    });
    editor_.inspector->insertTab(1, tab, tr("Models"));
}

std::string AnnotationHost::add_annotation_class(const QString& name) {
    try {
        const std::string id = service_->add_class(name.toStdString());
        if (editor_.class_added) {
            editor_.class_added();
        }
        changed();
        return id;
    } catch (const std::exception& error) {
        QMessageBox::warning(this, tr("Cannot add class"), QString::fromUtf8(error.what()));
        return {};
    }
}

std::string AnnotationHost::choose_annotation_class() {
    if (!service_) {
        return {};
    }
    return studio::choose_annotation_class(this, service_->binding().classes,
        [this](const QString& name) { return add_annotation_class(name); });
}

void AnnotationHost::set_models(const std::vector<jocelin::model::ModelEntry>& models) {
    if (models_) {
        models_->set_models(models);
    }
}

void AnnotationHost::synchronize_selection() {
    if (!models_) {
        return;
    }
    const jocelin::model::ModelEntry* model = service_ ? service_->find_model(service_->selected_model_id()) : nullptr;
    const QSignalBlocker branch_blocker(weight_branch_);
    weight_branch_->clear();
    weight_branch_->setPlaceholderText(model ? tr("No weight selected") : tr("No model selected"));
    if (model) {
        for (const jocelin::model::ModelWeight& branch : model->weights) {
            const QString id = QString::fromStdString(branch.id);
            weight_branch_->addItem(id, id);
        }
        const QString weight_id = service_->selected_weight_id();
        weight_branch_->setCurrentIndex(weight_branch_->findData(weight_id));
        const jocelin::model::ModelWeight* weight = jocelin::model::find_weight(*model, weight_id.toStdString());
        if (weight) {
            models_->set_current_weight(service_->selected_model_id(), weight->format, weight_id);
        } else {
            models_->set_current_model_id(service_->selected_model_id());
        }
    }
    weight_branch_->setEnabled(weight_branch_->count() > 0);
}

void AnnotationHost::refresh_samples() {
    if (available()) {
        browser()->filter()->refresh_classes();
        editor_.refresh_samples();
    }
}

void AnnotationHost::refresh_prediction() {
    if (available()) {
        editor_.refresh_prediction();
    }
}

bool AnnotationHost::confirm_transition() {
    return !editor_.confirm_transition || editor_.confirm_transition();
}

void AnnotationHost::clear_draft() {
    if (editor_.clear_draft) {
        editor_.clear_draft();
    }
}

void AnnotationHost::open_sample(const QString& sample_id, const QStringList& sample_ids,
                                 const std::function<void()>& activate) {
    if (!service_ || !browser() || sample_id.isEmpty()) {
        return;
    }
    const auto& samples = service_->binding().samples;
    if (std::none_of(samples.begin(), samples.end(), [&sample_id](const TaskSampleBinding& sample) {
            return QString::fromStdString(sample.sample_id) == sample_id;
        })) {
        return;
    }
    QSet<QString> scope;
    for (const QString& id : sample_ids) {
        if (!id.isEmpty()) {
            scope.insert(id);
        }
    }
    scope.insert(sample_id);
    browser()->set_transient_sample_ids(scope, sample_id);
    activate();
    // The existing Annotation filters may exclude the requested sample.
    // Keep the Results subset and let the browser select a visible sample.
    if (browser()->currentItem() && !browser()->currentItem()->isHidden()) {
        browser()->scrollToItem(browser()->currentItem(), QAbstractItemView::EnsureVisible);
    }
}

} // namespace studio
