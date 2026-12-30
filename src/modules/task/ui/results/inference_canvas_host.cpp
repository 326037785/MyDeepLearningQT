#include "modules/task/ui/results/inference_canvas_host.h"

#include "modules/task/presentation/preview_layers.h"
#include "modules/task/ui/annotation/editors/image_heatmap_canvas.h"
#include "modules/task/ui/results/image_result_canvas.h"
#include "modules/task/ui/results/inference_canvas_spec.h"
#include <QDateTime>
#include <QFileInfo>
#include <QLabel>

namespace studio {

InferenceCanvasHost::InferenceCanvasHost(QWidget* parent)
    : QStackedWidget(parent), image_(new ImageResultCanvas(this)),
      classification_(new ClassificationCanvas(this)), unsupported_(new QLabel(this)) {
    setObjectName("inferenceCanvasStack");
    image_->setObjectName("inferenceSegmentationCanvas");
    classification_->setObjectName("inferenceClassificationCanvas");
    unsupported_->setAlignment(Qt::AlignCenter);
    unsupported_->setTextFormat(Qt::PlainText);
    addWidget(image_);
    addWidget(classification_);
    addWidget(unsupported_);
    setCurrentWidget(unsupported_);
}

bool InferenceCanvasHost::bind(const std::string& task_id) {
    if (task_id_ != task_id) {
        clear();
        task_id_ = task_id;
    }
    const InferenceCanvasMode mode = inference_canvas_mode(task_id);
    if (mode == InferenceCanvasMode::Classification) {
        setCurrentWidget(classification_);
    } else if (mode == InferenceCanvasMode::Image) {
        setCurrentWidget(image_);
    } else {
        unsupported_->setText(QObject::tr("Unsupported inference task: %1").arg(QString::fromStdString(task_id)));
        setCurrentWidget(unsupported_);
        return false;
    }
    return true;
}

bool InferenceCanvasHost::supported() const {
    return currentWidget() == image_ || currentWidget() == classification_;
}

QString InferenceCanvasHost::layer_title() const {
    return currentWidget() == classification_ ? QObject::tr("Heatmap") : QObject::tr("Inference");
}

bool InferenceCanvasHost::show_image(const QString& path) {
    if (!supported()) {
        return false;
    }
    const QFileInfo source(path);
    const QString key = path + QChar(0) + QString::number(source.lastModified().toMSecsSinceEpoch())
        + '/' + QString::number(source.size());
    // bind() invalidates this key on task changes. Weight changes retain the viewport.
    if (key == image_key_) {
        return true;
    }
    if (currentWidget() == classification_) {
        const QImage image(path);
        if (image.isNull()) {
            clear();
            return false;
        }
        classification_->clear_canvas();
        classification_->set_image(image);
    } else if (!image_->load(path, nullptr)) {
        clear();
        return false;
    }
    image_key_ = key;
    return true;
}

void InferenceCanvasHost::set_prediction(PreviewLayers layers) {
    if (currentWidget() == classification_) {
        classification_->set_heatmap(layers.heatmap);
    } else if (currentWidget() == image_) {
        image_->set_prediction(std::move(layers));
    }
}

void InferenceCanvasHost::set_prediction_visible(bool visible) {
    image_->set_prediction_visible(visible);
    classification_->set_heatmap_visible(visible);
}

void InferenceCanvasHost::set_heatmap_visible(bool visible) {
    image_->set_heatmap_visible(visible);
}

void InferenceCanvasHost::set_annotation_visible(bool visible) {
    image_->set_annotation_visible(visible);
}

void InferenceCanvasHost::set_annotation_text(const QString& text) {
    image_->set_annotation_text(text);
}

void InferenceCanvasHost::clear() {
    image_key_.clear();
    image_->clear();
    classification_->clear_canvas();
    unsupported_->clear();
}

} // namespace studio
