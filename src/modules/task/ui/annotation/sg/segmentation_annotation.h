#pragma once

#include "modules/task/ui/annotation/editors/mask_canvas.h"

#include "modules/workflow/model/workflow.h"
#include <common/geometry/interval.h>

#include <QColor>
#include <QImage>
#include <QHash>
#include <QPoint>
#include <QPointer>
#include <QPolygonF>
#include <QSet>
#include <QStringList>
#include <QTransform>
#include <QWidget>

#include <functional>
#include <optional>
#include <vector>

class QCheckBox;
class QKeyEvent;
class QLabel;
class QResizeEvent;
class QSlider;
class QSplitter;
class QTableWidget;
class QTabWidget;
class QToolButton;
class QUndoStack;
class QPainter;

namespace studio {

class RoiEditor;

class SampleBrowser;

class SegmentationAnnotationWidget final : public QWidget {
public:
    SampleBrowser* browser() const { return images_; }
    RoiEditor* roi_editor = nullptr;
    explicit SegmentationAnnotationWidget(QWidget* parent = nullptr, QTabWidget* inspector = nullptr);

    void set_task_dataset(const std::vector<TaskSampleBinding>& samples);
    void refresh_samples(const std::vector<TaskSampleBinding>& samples,
                         const std::vector<std::string>& reload_sample_ids);
    MaskCanvas* canvas() const { return canvas_; }
    void set_inference_result(std::function<const InferenceResultSet*()> current_result,
                              const QHash<int, QString>& model_classes = {},
                              const std::vector<jocelin::model::ModelClass>& model_schema = {},
                              const std::vector<AnnotationClass>& task_classes = {});
    void refresh_inference_layers();
    bool confirm_transition();
    std::function<void(const QString&)> status;
    std::function<bool(const std::string&, const QImage&)> save_mask;
    std::function<void(const std::vector<std::string>&, const std::string&)>
        sample_split_requested;
    std::function<void(const std::vector<std::string>&)> samples_empty_requested;

protected:
    void resizeEvent(QResizeEvent* event) override;

private:
    void load_index(int index);
    bool save_current();
    void set_selected_empty(const std::vector<std::string>& ids);
    void update_layer_controls();
    void update_context_label();
    void refresh_sample_status();
    void apply_responsive_layout(bool force = false);
    void set_side_panel_width(int index, bool shown, int preferred_width);

    std::vector<TaskSampleBinding> sample_bindings_;
    QStringList display_names_;
    std::function<const InferenceResultSet*()> current_result_;
    QHash<int, QString> prediction_class_names_;
    std::vector<jocelin::model::ModelClass> prediction_model_schema_;
    std::vector<AnnotationClass> prediction_task_classes_;
    int current_index_ = -1;
    int threshold_low_ = 128;
    int threshold_high_ = 255;
    bool threshold_outside_ = false;
    bool remember_thresholds_ = false;
    SampleBrowser* images_ = nullptr;
    QSplitter* content_splitter_ = nullptr;
    QToolButton* toggle_samples_ = nullptr;
    QToolButton* toggle_classes_ = nullptr;
    MaskCanvas* canvas_ = nullptr;
    QLabel* context_ = nullptr;
    QLabel* state_ = nullptr;
    QLabel* samples_title_ = nullptr;
    QLabel* quality_ = nullptr;
    QLabel* result_details_ = nullptr;
    QTableWidget* confusion_matrix_ = nullptr;
    QLabel* brush_size_caption_ = nullptr;
    QLabel* layer_caption_ = nullptr;
    QLabel* opacity_caption_ = nullptr;
    QCheckBox* annotation_layer_ = nullptr;
    QCheckBox* prediction_layer_ = nullptr;
    QCheckBox* heatmap_layer_ = nullptr;
    QCheckBox* mask_layer_ = nullptr;
    QSlider* brush_size_slider_ = nullptr;
    QSlider* opacity_slider_ = nullptr;
    bool current_image_portrait_ = false;
    int responsive_layout_mode_ = -1;
};

} // namespace studio
