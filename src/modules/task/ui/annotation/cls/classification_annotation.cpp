#include "modules/task/ui/annotation/tools/roi_editor.h"
#include "modules/task/ui/annotation/shared/annotation_panels.h"
#include "modules/task/ui/annotation/shared/annotation_image_info.h"
#include "modules/task/ui/samples/annotation_samples.h"
#include "modules/task/ui/annotation/cls/classification_annotation.h"
#include "modules/task/ui/annotation/shared/annotation_panel_toggle.h"

#include "common/ui/ui_metrics.h"
#include "modules/task/presentation/sample_presentation.h"
#include "modules/task/ui/image/image_viewport_transform.h"
#include "modules/task/ui/results/result_metrics_view.h"

#include <QAbstractItemView>
#include <QAction>
#include <QCheckBox>
#include <QFileInfo>
#include <QFrame>
#include <QHBoxLayout>
#include <QIcon>
#include <QImageReader>
#include <QInputDialog>
#include <QLabel>
#include <QListWidget>
#include <QMenu>
#include <QPainter>
#include <QPixmap>
#include <QPushButton>
#include <QResizeEvent>
#include <QSplitter>
#include <QStyle>
#include <QTableWidget>
#include <QTabWidget>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <iterator>
#include <utility>

namespace studio {

namespace {

QVector<ResultPresentationItem> present_result(
    const jocelin::result::cls::ClsResult& result, const QStringList& class_names) {
    ResultPresentationItem item;
    const int index = result.predicted_class;
    item.text = result.predicted_class == -1 ? QObject::tr("Unknown")
        : index >= 0 && index < class_names.size() ? class_names[index]
        : QObject::tr("Class %1").arg(result.predicted_class);
    item.attributes.append({QObject::tr("Confidence"),
                            QString::number(result.confidence * 100.0, 'f', 1) + "%"});
    return {item};
}

QColor classification_color(int index) {
    static const QColor colors[]{QColor("#1F8A9E"), QColor("#D18432"), QColor("#458C63"),
                                 QColor("#C34655"), QColor("#5B66AD"), QColor("#B55E96")};
    return colors[index % static_cast<int>(std::size(colors))];
}

QIcon class_icon(int index, const std::vector<AnnotationClass>& classes) {
    QColor color = index < static_cast<int>(classes.size())
        ? QColor(QString::fromStdString(classes[static_cast<size_t>(index)].color)) : QColor{};
    if (!color.isValid()) {
        color = classification_color(index);
    }
    return annotation_class_icon(color);
}

} // namespace


ClassificationAnnotationWidget::ClassificationAnnotationWidget(QWidget* parent, QTabWidget* inspector) : QWidget(parent) {
    setObjectName("classificationAnnotationWorkspace");
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(6);

    auto* context_bar = new QFrame(this);
    context_bar->setObjectName("classificationContextBar");
    auto* context_layout = new QHBoxLayout(context_bar);
    context_layout->setContentsMargins(10, 6, 10, 6);
    auto* title = new QLabel(tr("CLASSIFICATION LABELING"), context_bar);
    title->setProperty("eyebrow", true);
    context_ = new QLabel(tr("Import images to begin"), context_bar);
    context_->setObjectName("classificationContextLabel");
    context_->setProperty("overviewValue", true);
    QToolButton* toggle_images = make_annotation_panel_toggle(
        context_bar, tr("Images"), "classificationToggleImagesButton");
    QToolButton* toggle_classes = make_annotation_panel_toggle(
        context_bar, tr("Inspector"), "classificationToggleClassesButton");
    context_layout->addWidget(title);
    context_layout->addSpacing(10);
    context_layout->addWidget(toggle_images);
    context_layout->addWidget(toggle_classes);
    heatmap_layer_ = new QCheckBox(tr("Heatmap"), context_bar);
    heatmap_layer_->setObjectName("classificationHeatmapLayerCheck");
    heatmap_layer_->setEnabled(false);
    root->addWidget(context_bar);

    auto* splitter = new QSplitter(Qt::Horizontal, this);
    splitter->setObjectName("classificationContentSplitter");

    auto* images_panel = new QFrame(splitter);
    images_panel->setObjectName("classificationImagesPanel");
    images_panel->setMinimumWidth(0);
    images_panel->setMaximumWidth(300);
    auto* images_layout = new QVBoxLayout(images_panel);
    images_layout->setContentsMargins(8, 8, 8, 8);
    images_title_ = new QLabel(tr("IMAGES"), images_panel);
    images_title_->setProperty("eyebrow", true);
    auto* images_hint = new QLabel(tr("Right-click a thumbnail to assign its class."), images_panel);
    images_hint->setProperty("meta", true);
    images_hint->setWordWrap(true);
    images_ = new SampleBrowser(images_panel);
    images_->setObjectName("classificationImageList");
    images_->setIconSize(QSize(56, 42));
    images_->setUniformItemSizes(true);
    images_->setTextElideMode(Qt::ElideMiddle);
    images_->setSelectionMode(QAbstractItemView::ExtendedSelection);
    images_->setContextMenuPolicy(Qt::CustomContextMenu);
    images_layout->addWidget(images_title_);
    images_layout->addWidget(images_hint);
    images_layout->addWidget(images_->filter());
    images_layout->addWidget(images_, 1);

    auto* preview_panel = new QFrame(splitter);
    preview_panel->setObjectName("classificationPreviewPanel");
    auto* preview_layout = new QVBoxLayout(preview_panel);
    preview_layout->setContentsMargins(0, 0, 0, 0);

    auto* review_bar = new QFrame(preview_panel);
    review_bar->setObjectName("classificationReviewBar");
    auto* review_layout = new QHBoxLayout(review_bar);
    review_layout->setContentsMargins(10, 5, 10, 5);
    review_layout->setSpacing(8);
    review_state_ = new QLabel(tr("Confidence: —"), review_bar);
    review_state_->setObjectName("classificationReviewState");
    review_state_->setProperty("meta", true);
    review_layout->addStretch();
    review_layout->addWidget(review_state_);
    preview_layout->addWidget(review_bar);

    image_labels_ = new QLabel(preview_panel);
    image_labels_->setObjectName("classificationImageLabels");
    image_labels_->setTextFormat(Qt::RichText);
    image_labels_->setWordWrap(true);
    image_labels_->setTextInteractionFlags(Qt::LinksAccessibleByMouse | Qt::LinksAccessibleByKeyboard);
    connect(image_labels_, &QLabel::linkActivated, this, [this](const QString& link) {
        if (link != "prediction" || result_items_.isEmpty()) {
            return;
        }
        if (result_popup_) {
            result_popup_->close();
        }
        result_popup_ = show_result_properties(
            image_labels_, image_labels_->mapToGlobal(image_labels_->rect().bottomLeft()), result_items_.front());
    });
    preview_ = new ClassificationCanvas(preview_panel, image_labels_);
    preview_->setObjectName("classificationPreview");
    preview_->setToolTip(tr("Right-click to assign a class to the current image."));
    preview_layout->addWidget(preview_, 1);
    preview_layout->addWidget(new AnnotationImageInfo(preview_,
        [this] { return current_image_.size(); },
        [this](const QPoint& point) -> QPoint {
            const QRect target = QStyle::alignedRect(preview_->layoutDirection(), preview_->alignment(),
                preview_->pixmap(Qt::ReturnByValue).size(), preview_->contentsRect());
            if (target.isEmpty()) {
                return {-1, -1};
            }
            return {static_cast<int>(std::floor((point.x() - target.x()) *
                        static_cast<double>(current_image_.width()) / target.width())),
                    static_cast<int>(std::floor((point.y() - target.y()) *
                        static_cast<double>(current_image_.height()) / target.height()))};
        }));
    roi_editor = new RoiEditor(preview_, [this] {
        return QRectF(QStyle::alignedRect(preview_->layoutDirection(), preview_->alignment(),
            preview_->pixmap(Qt::ReturnByValue).size(), preview_->contentsRect()));
    }, context_layout, review_layout);
    context_layout->addWidget(context_, 1);
    context_layout->addWidget(heatmap_layer_);
    roi_editor->set_browser(browser());
    images_->visibility_changed = [this] { roi_editor->refresh_actions(); };
    connect(roi_editor->tool, &QToolButton::toggled, review_state_, &QWidget::setHidden);

    auto* classes_panel = new ClassAssignmentPanel(splitter,
        tr("Choose a class, then assign it to the selected images."),
        tr("No classes yet. Add the first class or right-click an image."),
        tr("Assign to selected images"));
    assignment_ = classes_panel;
    classes_ = classes_panel->classes;
    assign_ = classes_panel->assign;
    empty_hint_ = classes_panel->empty_hint;

    QTabWidget* tabs = inspector ? inspector : new QTabWidget(splitter);
    tabs->setObjectName("classificationAnnotationInspector");
    tabs->setMinimumWidth(0);
    tabs->addTab(classes_panel, tr("Classes"));
    const AnnotationResultPage result_page = annotation_results_page(
        tabs,
        "classificationAnnotationResultsPage",
        "classificationAnnotationResultDetails",
        "classificationAnnotationModelMetrics",
        "classificationAnnotationConfusionMatrix");
    result_details_ = result_page.details;
    model_metrics_ = result_page.metrics;
    confusion_matrix_ = result_page.matrix;
    if (model_metrics_) {
        model_metrics_->setText(tr("No model evaluation data."));
    }

    splitter->addWidget(images_panel);
    splitter->addWidget(preview_panel);
    splitter->addWidget(tabs);
    splitter->setCollapsible(0, true);
    splitter->setCollapsible(1, false);
    splitter->setCollapsible(2, true);
    splitter->setStretchFactor(1, 1);
    splitter->setSizes({240, 700, 360});
    root->addWidget(splitter, 1);
    connect(toggle_images, &QToolButton::toggled, this, [splitter](bool shown) {
        auto sizes = splitter->sizes();
        sizes[0] = shown ? 240 : 0;
        splitter->setSizes(sizes);
    });
    connect(toggle_classes, &QToolButton::toggled, this, [splitter](bool shown) {
        auto sizes = splitter->sizes();
        sizes[2] = shown ? 360 : 0;
        splitter->setSizes(sizes);
    });

    images_->current_requested = [this](int index, const QString&) {
        load_row(index);
        return true;
    };
    images_->split_requested = [this](const std::vector<std::string>& ids, const std::string& split) {
        if (sample_split_requested) {
            sample_split_requested(ids, split);
        }
    };
    images_->extend_context_menu = [this](QMenu& menu, const std::vector<std::string>&) {
        append_class_actions(menu);
    };
    for (QLabel* surface : {static_cast<QLabel*>(preview_), image_labels_}) {
        surface->setContextMenuPolicy(Qt::CustomContextMenu);
        connect(surface, &QLabel::customContextMenuRequested, this, [this, surface](const QPoint& position) {
            show_class_menu(surface->mapToGlobal(position));
        });
    }
    connect(heatmap_layer_, &QCheckBox::toggled, preview_, &ClassificationCanvas::set_heatmap_visible);
    assignment_->add_requested = [this] { prompt_for_class(); };
    assignment_->assign_requested = [this](int selected) {
        if (images_->selectedItems().isEmpty()) {
            return;
        }
        if (selected < 0) {
            selected = prompt_for_class() - 1;
        }
        if (selected >= 0) {
            assign_selected(selected);
        }
    };
}

void ClassificationAnnotationWidget::set_inference_result(
    std::function<const InferenceResultSet*()> current_result,
    const QStringList& model_classes,
    const jocelin::metric::cls::ClsScopeMetrics* aggregate)
{
    current_result_ = std::move(current_result);
    const auto* result = current_result_ ? current_result_() : nullptr;
    prediction_class_names_ = model_classes;
    if (model_metrics_) {
        if (!result) {
            model_metrics_->setText(tr("No inference result."));
        } else if (!aggregate || !aggregate->available) {
            model_metrics_->setText(tr("No labeled evaluation data for this model and weight."));
        } else {
            model_metrics_->setText(
                tr("Accuracy: %1\nPrecision: %2\nRecall: %3\nF1: %4")
                    .arg(metric_text(true, aggregate->accuracy))
                    .arg(metric_text(true, aggregate->precision))
                    .arg(metric_text(true, aggregate->recall))
                    .arg(metric_text(true, aggregate->f1)));
        }
    }
    if (confusion_matrix_) {
        bool show_matrix = false;
        if (result && aggregate && aggregate->available && !aggregate->confusion_matrix.empty()) {
            const auto& matrix = aggregate->confusion_matrix;
            const int columns = matrix.front().empty() ? 0 : static_cast<int>(matrix.front().size());
            QStringList class_names = model_classes;
            QStringList actual_labels;
            QStringList predicted_labels;
            if (!class_names.isEmpty() && columns == class_names.size() + 1) {
                actual_labels = class_names;
                predicted_labels = class_names;
                predicted_labels.append(tr("Rejected"));
            } else if (!class_names.isEmpty() && columns == class_names.size()) {
                actual_labels = class_names;
                predicted_labels = class_names;
            } else {
                const int class_count = columns > 0 ? columns - 1 : 0;
                for (int index = 0; index < class_count; ++index) {
                    actual_labels.append(tr("Class %1").arg(index));
                }
                predicted_labels = actual_labels;
                if (columns == class_count + 1 && columns > 0) {
                    predicted_labels.append(tr("Rejected"));
                }
            }
            if (!actual_labels.isEmpty() && !predicted_labels.isEmpty()) {
                populate_confusion_matrix_table(
                    confusion_matrix_, matrix, actual_labels, predicted_labels);
                show_matrix = true;
            }
        }
        confusion_matrix_->setVisible(show_matrix);
    }
    refresh_inference_result();
}

void ClassificationAnnotationWidget::refresh_inference_result() {
    if (result_popup_) {
        result_popup_->close();
    }
    result_items_.clear();
    confidence_ = 0.0;
    current_heatmap_ = {};

    const auto* result = current_result_ ? current_result_() : nullptr;
    if (result && current_row_ >= 0 && current_row_ < image_paths_.size()) {
        for (const auto& reference : result->samples) {
            const auto* value = std::get_if<jocelin::result::cls::ClsResult>(&reference.result);
            if (!value || reference.source_sample_id != sample_bindings_[static_cast<size_t>(current_row_)].sample_id ||
                QFileInfo(QString::fromStdString(value->image_path)).absoluteFilePath() != image_paths_[current_row_]) continue;
            confidence_ = value->confidence;
            result_items_ = present_result(*value, prediction_class_names_);
            current_heatmap_ = QImage(QString::fromStdString(value->heatmap_path));
            break;
        }
    }

    heatmap_layer_->setEnabled(!current_heatmap_.isNull());
    update_review_state();
    update_preview();
}

void ClassificationAnnotationWidget::set_dataset(
    const std::vector<TaskSampleBinding>& samples,
    const QStringList& class_names,
    const QVector<int>& class_labels,
    const std::vector<AnnotationClass>& class_metadata)
{
    sample_bindings_.clear();
    image_paths_.clear();
    display_names_.clear();
    class_labels_.clear();
    class_names_ = class_names;
    class_metadata_ = class_metadata;
    for (int sample_index = 0;
         sample_index < static_cast<int>(samples.size());
         ++sample_index) {
        const auto& sample = samples[static_cast<size_t>(sample_index)];
        if (!annotation_sample_visible(sample)) {
            continue;
        }
        sample_bindings_.push_back(sample);
        image_paths_.push_back(QFileInfo(QString::fromStdString(
            sample.image_paths.front())).absoluteFilePath());
        display_names_.push_back(image_display_name(sample_index, sample));
        class_labels_.push_back(class_labels.value(sample_index, -1));
    }
    current_row_ = -1;
    current_image_ = {};
    rebuild_classes();
    images_->clear();
    refresh_images();
    if (!image_paths_.isEmpty()) {
        load_row(images_->current_source_index());
    }
    else {
        current_row_ = -1;
        current_image_ = {};
        context_->setText(tr("No valid imported images are connected"));
        context_->setToolTip({});
        refresh_inference_result();
        roi_editor->set_sample({}, {});
        preview_->setText(tr("Import images in the connected Dataset node"));
    }
}

void ClassificationAnnotationWidget::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    update_preview();
}

void ClassificationAnnotationWidget::load_row(int row) {
    if (row < 0 || row >= image_paths_.size()) {
        current_row_ = -1;
        current_image_ = {};
        context_->clear();
        context_->setToolTip({});
        roi_editor->set_sample({}, {});
        refresh_inference_result();
        assign_->setEnabled(false);
        preview_->setText(tr("No matching samples"));
        return;
    }
    current_row_ = row;
    current_image_ = QImage(image_paths_[row]);
    const QSize dimensions = current_image_.size();
    roi_editor->set_sample(sample_bindings_[row].sample_id, dimensions);
    const int label = class_labels_.value(row, -1);
    const QString class_state = label >= 0 && label < class_names_.size()
        ? tr("Class: %1").arg(class_names_[label]) : tr("Unassigned");
    context_->setText(tr("%1 / %2  |  %3  |  %4 × %5")
        .arg(row + 1)
        .arg(image_paths_.size())
        .arg(display_names_.value(row))
        .arg(dimensions.width())
        .arg(dimensions.height()));
    if (row < static_cast<int>(sample_bindings_.size()))
        context_->setToolTip(sample_image_tooltip(
            display_names_.value(row),
            sample_bindings_[static_cast<size_t>(row)],
            class_state));
    classes_->setCurrentRow(label >= 0 && label < class_names_.size() ? label : -1);
    assign_->setEnabled(true);
    assign_->setToolTip({});
    refresh_inference_result();
}

void ClassificationAnnotationWidget::update_preview() {
    if (!preview_) return;
    if (current_image_.isNull()) {
        preview_->clear_canvas();
        preview_->setText(tr("The selected image could not be loaded"));
        return;
    }
    preview_->set_image(current_image_);
    preview_->set_heatmap(current_heatmap_);
}

void ClassificationAnnotationWidget::update_review_state() {
    if (!review_state_) {
        return;
    }
    const auto class_color = [this](const QString& name) {
        for (const AnnotationClass& metadata : class_metadata_) {
            if (QString::fromStdString(metadata.name) != name) {
                continue;
            }
            const QColor color(QString::fromStdString(metadata.color));
            if (color.isValid()) {
                return color.name();
            }
            break;
        }
        return QString{};
    };
    const int label = class_labels_.value(current_row_, -1);
    const bool has_ground_truth = label >= 0 && label < class_names_.size();
    const QString ground_truth_name = has_ground_truth ? class_names_[label] : tr("Unassigned");
    const QString ground_truth_color = has_ground_truth ? class_color(ground_truth_name) : QString{};
    const QString ground_truth_name_html = ground_truth_color.isEmpty()
        ? ground_truth_name.toHtmlEscaped()
        : QStringLiteral("<span style=\"color:%1\">%2</span>")
              .arg(ground_truth_color, ground_truth_name.toHtmlEscaped());
    const QString ground_truth = tr("Gt: %1").arg(ground_truth_name_html);
    if (result_items_.isEmpty()) {
        image_labels_->setText(ground_truth);
        review_state_->setText(tr("Confidence: —"));
        result_details_->setText(tr("No inference result for this image."));
        return;
    }

    const QString prediction = result_items_.front().text;
    const QString confidence = QString::number(confidence_ * 100.0, 'f', 1);
    QString prediction_color = class_color(prediction);
    if (prediction_color.isEmpty()) {
        prediction_color = QStringLiteral("#F2F7F6");
    }
    const QString prediction_link = QStringLiteral("<a href=\"prediction\" style=\"color:%1\">%2</a>")
        .arg(prediction_color, prediction.toHtmlEscaped());
    result_details_->setText(tr("Prediction: %1\nConfidence: %2%").arg(prediction, confidence));
    image_labels_->setText(tr("Pre: %1").arg(prediction_link) + QStringLiteral("<br/>") + ground_truth);
    review_state_->setText(tr("Confidence: %1%").arg(confidence));
}

void ClassificationAnnotationWidget::refresh_images() {
    int assigned = 0;
    std::vector<SampleBrowserEntry> entries;
    for (int row = 0; row < image_paths_.size(); ++row) {
        const int label = class_labels_.value(row, -1);
        const bool valid_label = label >= 0 && label < class_names_.size();
        assigned += valid_label ? 1 : 0;
        const QString state = valid_label ? tr("Class: %1").arg(class_names_[label])
            : tr("Unassigned - right-click to set class");
        SampleBrowserEntry entry = annotation_sample_entry(
            sample_bindings_[static_cast<size_t>(row)], row, row, state);
        entry.display_name = display_names_.value(row);
        entry.tooltip = sample_image_tooltip(entry.display_name,
            sample_bindings_[static_cast<size_t>(row)], state);
        if (images_->count() == image_paths_.size()) {
            images_->update_entry_state(row, entry.display_name, entry.annotation_state,
                entry.split_state, entry.tooltip);
        } else {
            entries.push_back(std::move(entry));
        }
    }
    if (images_->count() != image_paths_.size()) {
        images_->set_entries(entries);
    }
    images_title_->setText(tr("IMAGES  (%1 assigned / %2)").arg(assigned).arg(image_paths_.size()));
}

void ClassificationAnnotationWidget::rebuild_classes() {
    const int selected = classes_->currentRow();
    classes_->clear();
    for (int index = 0; index < class_names_.size(); ++index) {
        QListWidgetItem* item = new QListWidgetItem(class_icon(index, class_metadata_), class_names_[index], classes_);
        if (index < static_cast<int>(class_metadata_.size())) {
            item->setData(Qt::UserRole, QString::fromStdString(class_metadata_[static_cast<size_t>(index)].id));
        }
        item->setSizeHint(QSize(0, 28));
    }
    classes_->setCurrentRow(std::clamp(selected, -1, class_names_.size() - 1));
    empty_hint_->setVisible(class_names_.isEmpty());
    assign_->setEnabled(current_row_ >= 0);
    assign_->setToolTip(current_row_ >= 0 ? QString{} : tr("Select an image before assigning a class."));
}

void ClassificationAnnotationWidget::show_class_menu(const QPoint& global_position) {
    if (current_row_ < 0) {
        return;
    }
    QMenu menu(this);
    images_->append_context_actions(menu, images_->selected_sample_ids());
    menu.exec(global_position);
}

void ClassificationAnnotationWidget::append_class_actions(QMenu& menu) {
    auto* class_menu = menu.addMenu(tr("Assign class"));
    if (!class_names_.isEmpty()) {
        for (int index = 0; index < class_names_.size(); ++index) {
            auto* action = class_menu->addAction(classes_->item(index)->icon(), class_names_[index]);
            action->setCheckable(true);
            action->setChecked(class_labels_.value(current_row_, -1) == index);
            connect(action, &QAction::triggered, this, [this, index] { assign_selected(index); });
        }
        class_menu->addSeparator();
    }
    auto* add = class_menu->addAction(
        class_names_.isEmpty() ? tr("Add first class...") : tr("Add new class..."));
    connect(add, &QAction::triggered, this, [this] {
        const int value = prompt_for_class();
        if (value > 0) assign_selected(value - 1);
    });

    menu.addSeparator();
    auto* empty = menu.addAction(tr("Set as empty"));
    empty->setObjectName("annotationSetAsEmptyAction");
    empty->setEnabled(false);
    empty->setToolTip(tr("Classification requires an assigned class."));
}

int ClassificationAnnotationWidget::prompt_for_class() {
    bool accepted = false;
    const QString selected = QInputDialog::getItem(this,
        class_names_.isEmpty() ? tr("Create the first classification class") : tr("Choose classification class"),
        class_names_.isEmpty() ? tr("Class name") : tr("Choose an existing class or type a new name"),
        class_names_, std::max(0, classes_->currentRow()), true, &accepted).trimmed();
    return accepted ? add_or_select_class(selected) : 0;
}

int ClassificationAnnotationWidget::add_or_select_class(const QString& requested_name) {
    const QString name = requested_name.trimmed();
    if (name.isEmpty()) return 0;
    auto find_name = [this, &name] {
        for (int candidate = 0; candidate < class_names_.size(); ++candidate)
            if (class_names_[candidate].compare(name, Qt::CaseInsensitive) == 0)
                return candidate;
        return -1;
    };
    int index = find_name();
    if (index < 0) {
        if (!class_add_requested) {
            return 0;
        }
        std::vector<AnnotationClass> classes = class_add_requested(name);
        if (classes.empty()) {
            return 0;
        }
        index = class_names_.size();
        class_names_.push_back(QString::fromStdString(classes.back().name));
        class_metadata_ = std::move(classes);
        rebuild_classes();
    }
    classes_->setCurrentRow(index);
    return index + 1;
}

void ClassificationAnnotationWidget::assign_selected(int class_index) {
    if (class_index < 0 || class_index >= class_names_.size()) {
        return;
    }
    const QList<QListWidgetItem*> selected = images_->selectedItems();
    if (selected.isEmpty()) {
        return;
    }
    std::vector<std::string> sample_ids;
    sample_ids.reserve(static_cast<size_t>(selected.size()));
    for (QListWidgetItem* item : selected) {
        if (item->isHidden()) {
            continue;
        }
        const int row = images_->row(item);
        class_labels_[row] = class_index;
        sample_ids.push_back(sample_bindings_[static_cast<size_t>(row)].sample_id);
    }
    refresh_images();
    load_row(current_row_);
    if (class_assigned) {
        class_assigned(sample_ids, class_index);
    }
}

} // namespace studio
