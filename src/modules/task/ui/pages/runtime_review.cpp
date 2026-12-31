#include "modules/task/ui/pages/runtime_review.h"
#include "modules/task/ui/results/inference_canvas_spec.h"

#include "modules/task/application/annotation/segmentation_annotation_state.h"
#include "modules/task/application/task_workspace_service.h"
#include "modules/task/application/task_dataset_binding.h"
#include "modules/task/presentation/results/detection_result_presentation.h"
#include "modules/task/ui/models/project_model_browser.h"
#include "modules/task/ui/results/image_result_canvas.h"
#include "modules/task/ui/samples/sample_browser.h"
#include "modules/task/presentation/sample_presentation.h"

#include "modules/task/presentation/inference_preview_index.h"
#include <QFileInfo>
#include <QCheckBox>
#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QSet>
#include <QSignalBlocker>
#include <QTabWidget>
#include <QVBoxLayout>
#include <exception>
#include <utility>

namespace studio {

RuntimeReview::RuntimeReview(TaskWorkspaceService& service, const QString& sample_id,
                             const InferencePreviewIndex* previews, QWidget* parent)
    : QSplitter(Qt::Horizontal, parent), service_(service), previews_(previews) {
    setObjectName("runtimeReview");
    setChildrenCollapsible(false);
    auto* tabs = new QTabWidget(this);
    auto* list = new QWidget(tabs);
    auto* column = new QVBoxLayout(list);
    samples_ = new SampleBrowser(list);
    samples_->setObjectName("runtimeReviewSamples");
    samples_->bind_filter(&service, nullptr);
    column->addWidget(samples_->filter());
    column->addWidget(samples_, 1);
    tabs->addTab(list, tr("Samples"));
    models_ = new ProjectModelBrowser(tabs);
    models_->setObjectName("runtimeReviewModels");
    models_->set_management_actions_enabled(false);
    models_->set_detail_service(&service_);
    tabs->addTab(models_, tr("Models"));
    connect(tabs, &QTabWidget::currentChanged, this, [this](int index) {
        if (index == 1) { refresh_models(); }
    });

    auto* view = new QWidget(this);
    auto* layout = new QVBoxLayout(view);
    auto* bar = new QHBoxLayout;
    caption_ = new QLabel(view);
    caption_->setTextFormat(Qt::PlainText);
    images_ = new QComboBox(view);
    auto* overlay = new QCheckBox(tr("Annotations"), view);
    const bool independent = separate_heatmap(service_.task().task);
    overlay->setChecked(!independent);
    bar->addWidget(new QLabel(tr("Read only"), view));
    bar->addWidget(caption_, 1);
    bar->addWidget(images_);
    bar->addWidget(overlay);
    layout->addLayout(bar);
    canvas_ = new ImageResultCanvas(view);
    layout->addWidget(canvas_, 1);
    label_ = new QLabel(view);
    label_->setTextFormat(Qt::RichText);
    canvas_->set_annotation_visible(overlay->isChecked());
    label_->setVisible(overlay->isChecked());
    label_->setWordWrap(true);
    layout->addWidget(label_);
    prediction_ = new QLabel(view);
    prediction_->setTextFormat(Qt::PlainText);
    layout->addWidget(prediction_);
    prediction_->setVisible(previews_ && !independent);
    if (previews_) {
        auto* toggle = new QCheckBox(independent ? tr("Prediction") : tr("Inference"), view);
        toggle->setChecked(true);
        bar->addWidget(toggle);
        connect(toggle, &QCheckBox::toggled, canvas_, &ImageResultCanvas::set_prediction_visible);
        if (independent) {
            auto* heatmap = new QCheckBox(tr("Heatmap"), view);
            bar->addWidget(heatmap);
            connect(heatmap, &QCheckBox::toggled, canvas_, &ImageResultCanvas::set_heatmap_visible);
        } else {
            canvas_->set_heatmap_visible(true);
            connect(toggle, &QCheckBox::toggled, canvas_, &ImageResultCanvas::set_heatmap_visible);
            connect(toggle, &QCheckBox::toggled, prediction_, &QWidget::setVisible);
        }
    }
    connect(overlay, &QCheckBox::toggled, canvas_, &ImageResultCanvas::set_annotation_visible);
    connect(overlay, &QCheckBox::toggled, label_, &QWidget::setVisible);
    connect(images_, qOverload<int>(&QComboBox::currentIndexChanged), this, &RuntimeReview::show_image);
    addWidget(tabs);
    addWidget(view);
    setStretchFactor(1, 1);
    setSizes({350, 850});

    const auto& binding = service_.binding();
    // Do not open every image to build tooltips while inference is reading the same dataset.
    std::vector<SampleBrowserEntry> entries;
    entries.reserve(binding.samples.size());
    for (int i = 0; i < static_cast<int>(binding.samples.size()); ++i) {
        const auto& sample = binding.samples[i];
        if (sample.selected && !sample.image_paths.empty()) {
            const QString path = QString::fromStdString(sample.image_paths.front());
            entries.push_back({sample.sample_id, path, image_display_name(i, sample),
                               annotation_label(sample), split_label(sample.split), path, i});
        }
    }
    samples_->set_entries(entries);
    samples_->current_requested = [this](int index, const QString&) {
        select_sample(index);
        return true;
    };
    if (sample_id.isEmpty() || !samples_->activate_sample_id(sample_id)) {
        select_sample(samples_->current_source_index());
    }
}

QString RuntimeReview::current_sample_id() const {
    return samples_->current_sample_id();
}

void RuntimeReview::refresh_models() {
    if (models_->isVisible()) {
        models_->set_models(service_.models());
    }
}

void RuntimeReview::select_sample(int index) {
    const QSignalBlocker blocker(images_);
    images_->clear();
    const auto& samples = service_.binding().samples;
    if (index >= 0 && index < static_cast<int>(samples.size())) {
        const auto& paths = samples[index].image_paths;
        for (int i = 0; i < static_cast<int>(paths.size()); ++i) {
            images_->addItem(tr("Image %1").arg(i + 1));
        }
    }
    images_->setVisible(images_->count() > 1);
    show_image(images_->currentIndex());
}

void RuntimeReview::show_image(int image_index) {
    image_path_.clear();
    prediction_->clear();
    canvas_->clear();
    caption_->clear();
    caption_->setToolTip({});
    label_->clear();
    if (inference_canvas_mode(service_.task().task) == InferenceCanvasMode::Unsupported) {
        caption_->setText(QObject::tr("Unsupported inference task: %1").arg(QString::fromStdString(service_.task().task)));
        return;
    }
    const int index = samples_->current_source_index();
    const auto& binding = service_.binding();
    if (index < 0 || index >= static_cast<int>(binding.samples.size())) { return; }
    const auto& sample = binding.samples[index];
    if (image_index < 0 || image_index >= static_cast<int>(sample.image_paths.size())) { return; }
    const QString path = QString::fromStdString(sample.image_paths[image_index]);
    QString error;
    if (!canvas_->load(path, &error)) {
        caption_->setText(error);
        return;
    }
    caption_->setText(samples_->currentItem()->text().section('\n', 0, 0));
    caption_->setToolTip(path);
    image_path_ = QFileInfo(path).absoluteFilePath();
    refresh_prediction(image_path_);
    const auto& task = service_.task().task;
    try {
        if (task == "sg" && !sample.regions.empty()) {
            QImage mask = segmentation_annotation_image(sample);
            if (!mask.reinterpretAsFormat(QImage::Format_Indexed8)) {
                caption_->setText(tr("Cannot display annotation"));
                return;
            }
            QVector<QRgb> palette(256, qRgba(0, 0, 0, 0));
            QSet<int> present;
            for (const auto& region : sample.regions) {
                for (const auto& run : region.vRun) {
                    present.insert(run.label);
                }
            }
            QStringList names;
            for (int i = 1; i < palette.size() && i < static_cast<int>(binding.classes.size()); ++i) {
                if (!present.contains(i)) { continue; }
                const auto& schema = binding.classes[i];
                QColor color(QString::fromStdString(schema.color));
                if (!color.isValid()) { color = QColor(QString::fromStdString(default_class_color(i))); }
                palette[i] = color.rgba();
                names.append(QStringLiteral("<span style='color:%1'>■</span> %2")
                    .arg(color.name(), QString::fromStdString(schema.name).toHtmlEscaped()));
            }
            mask.setColorTable(palette);
            canvas_->set_annotation_overlay(mask);
            label_->setText(names.join(QStringLiteral(" · ")));
        } else if (task == "od") {
            const auto classes = service_.training_classes();
            QVector<ResultPresentationItem> boxes;
            for (const auto& box : sample.bbox_comps) {
                boxes.append(present_detection(box, classes, binding.classes));
            }
            canvas_->set_annotation_boxes(std::move(boxes));
        } else if (separate_heatmap(task)) {
            canvas_->set_annotation_text(image_target_label(binding, sample));
        } else if (task == "cls") {
            const auto* value = find_annotation_class_by_label(binding, sample.class_label);
            label_->setText(value ? QString::fromStdString(value->name).toHtmlEscaped() : tr("Unassigned"));
        }
    } catch (const std::exception& failure) {
        caption_->setText(QString::fromUtf8(failure.what()));
    }
}

void RuntimeReview::refresh_prediction(const QString& key) {
    if (!previews_ || image_path_.isEmpty()) { return; }
    if (!key.isEmpty()) {
        if (key != image_path_) { return; }
        prediction_dirty_ = true;
    }
    if (!prediction_dirty_ || isHidden()) { return; }
    prediction_dirty_ = false;
    PreviewLayers layers = previews_->lookup(service_, image_path_, current_sample_id());
    prediction_->setText(layers.prediction.isEmpty() ? QString{} : tr("Prediction: %1").arg(layers.prediction));
    canvas_->set_prediction(std::move(layers));
}

} // namespace studio
