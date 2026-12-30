#include "modules/task/ui/annotation/tools/roi_editor.h"
#include "modules/task/ui/annotation/shared/annotation_panels.h"
#include "modules/task/ui/annotation/shared/annotation_image_info.h"
#include "modules/task/ui/samples/annotation_samples.h"
#include "modules/task/ui/annotation/sg/segmentation_annotation.h"
#include "modules/task/ui/annotation/shared/annotation_panel_toggle.h"
#include "modules/task/presentation/result_presentation.h"
#include "modules/task/application/annotation/segmentation_annotation_state.h"

#include "common/ui/icon_provider.h"
#include "modules/task/ui/annotation/tools/annotation_tool_group_button.h"
#include "modules/task/presentation/sample_presentation.h"
#include "modules/task/ui/samples/sample_browser.h"
#include "modules/task/ui/results/result_metrics_view.h"
#include "common/ui/ui_metrics.h"
#include "common/ui/editing/confirm_transition.h"
#include "modules/settings/application/annotation_preferences.h"

#include <QAbstractButton>
#include <QAbstractItemView>
#include <QButtonGroup>
#include <QComboBox>
#include <QCheckBox>
#include <QDir>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFile>
#include <QFileInfo>
#include <QFormLayout>
#include <QFrame>
#include <QFontMetrics>
#include <QHBoxLayout>
#include <QImageWriter>
#include <QImageReader>
#include <QIcon>
#include <QKeyEvent>
#include <QLabel>
#include <QListWidget>
#include <QMessageBox>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPolygon>
#include <QPushButton>
#include <QResizeEvent>
#include <QSaveFile>
#include <QShortcut>
#include <QSizePolicy>
#include <QSlider>
#include <QSpinBox>
#include <QSplitter>
#include <QStyle>
#include <QTableWidget>
#include <QTabWidget>
#include <QToolButton>
#include <QUndoCommand>
#include <QUndoStack>
#include <QVBoxLayout>

#include <opencv2/imgproc.hpp>
#include <algorithm>
#include <utility>
#include <cmath>
#include <iterator>
#include <QWheelEvent>

namespace studio {

namespace {

QVector<ResultPresentationItem> present_result(
    const jocelin::result::sg::SgResult& result, const QHash<int, QString>& class_names) {
    QVector<ResultPresentationItem> items;
    for (const jocelin::result::sg::SgResult::Component& component : result.components) {
        if (!component.interest) {
            continue;
        }
        ResultPresentationItem item;
        item.text = class_names.value(component.label, QObject::tr("Class %1").arg(component.label));
        item.attributes.append({QObject::tr("Class"), item.text});
        item.attributes.append({QObject::tr("Area"), QObject::tr("%1 px").arg(component.area)});
        item.attributes.append({QObject::tr("Confidence"),
                                QString::number(component.confidence * 100.0, 'f', 1) + "%"});
        item.hit_test = [region = component.region](const QPointF& position) {
            return region.contains(static_cast<int>(std::floor(position.y())),
                                   static_cast<int>(std::floor(position.x())));
        };
        items.append(std::move(item));
    }
    return items;
}

QImage neutral_mask_overlay(const QImage& source) {
    if (source.isNull()) return {};
    const QImage labels = source.convertToFormat(QImage::Format_Grayscale8);
    QImage result(labels.size(), QImage::Format_ARGB32_Premultiplied);
    result.fill(Qt::transparent);
    for (int y = 0; y < labels.height(); ++y) {
        const uchar* input = labels.constScanLine(y);
        auto* output = reinterpret_cast<QRgb*>(result.scanLine(y));
        for (int x = 0; x < labels.width(); ++x)
            if (input[x] != 0) output[x] = QColor(235, 244, 242, 210).rgba();
    }
    return result;
}

} // namespace

SegmentationAnnotationWidget::SegmentationAnnotationWidget(QWidget* parent, QTabWidget* inspector) : QWidget(parent) {
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(ThemeTokens::Space1);

    auto* context_bar = new QFrame(this);
    context_bar->setObjectName("annotationContextBar");
    auto* context = new QHBoxLayout(context_bar);
    context->setContentsMargins(ThemeTokens::Space2, ThemeTokens::Space1,
                                ThemeTokens::Space2, ThemeTokens::Space1);
    context->setSpacing(ThemeTokens::Space1);
    auto make_icon_button = [](QWidget* parent, const QString& icon,
                               const QString& text, const QString& object_name,
                               bool checkable = false) {
        auto* button = new QToolButton(parent);
        button->setObjectName(object_name);
        button->setCheckable(checkable);
        button->setAutoRaise(false);
        IconProvider::configure(button, icon, text);
        return button;
    };
    auto* previous = make_icon_button(context_bar, "previous", tr("Previous sample"),
                                      "annotationPreviousButton");
    auto* next = make_icon_button(context_bar, "next", tr("Next sample"),
                                  "annotationNextButton");
    QToolButton* toggle_samples = make_annotation_panel_toggle(
        context_bar, tr("Samples"), "annotationToggleSamplesButton");
    QToolButton* toggle_classes = make_annotation_panel_toggle(
        context_bar, tr("Inspector"), "annotationToggleClassesButton");
    toggle_samples_ = toggle_samples;
    toggle_classes_ = toggle_classes;
    context_ = new QLabel(tr("No dataset selected"), context_bar);
    context_->setObjectName("annotationContextLabel");
    context_->setProperty("annotationContext", true);
    context_->setMinimumWidth(0);
    context_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    state_ = new QLabel(tr("Ready"), context_bar);
    state_->setObjectName("annotationState");
    state_->setProperty("muted", true);
    state_->setMinimumWidth(0);
    auto* undo = make_icon_button(context_bar, "undo", tr("Undo (Ctrl+Z)"),
                                  "segmentationUndoButton");
    auto* redo = make_icon_button(context_bar, "redo", tr("Redo (Ctrl+Y)"),
                                  "segmentationRedoButton");
    undo->setEnabled(false);
    redo->setEnabled(false);
    auto* save = make_icon_button(context_bar, "save", tr("Save mask"),
                                  "segmentationSaveMaskButton");
    save->setObjectName("segmentationSaveMaskButton");
    save->setProperty("accentSecondary", true);
    auto* zoom_out = make_icon_button(context_bar, "zoom-out", tr("Zoom out"),
                                      "annotationZoomOutButton");
    auto* zoom_value = new QLabel(tr("100%"), context_bar);
    zoom_value->setObjectName("annotationZoomValue");
    zoom_value->setMinimumWidth(QFontMetrics(zoom_value->font()).horizontalAdvance("1000%"));
    zoom_value->setAlignment(Qt::AlignCenter);
    auto* zoom_in = make_icon_button(context_bar, "zoom-in", tr("Zoom in"),
                                     "annotationZoomInButton");
    auto* zoom_fit = make_icon_button(context_bar, "fit", tr("Fit image"),
                                      "annotationZoomFitButton");
    context->addWidget(previous); context->addWidget(next);
    context->addWidget(toggle_samples); context->addWidget(toggle_classes);
    context->addWidget(context_, 1);
    context->addWidget(state_); context->addSpacing(ThemeTokens::Space1);
    context->addWidget(zoom_out); context->addWidget(zoom_value); context->addWidget(zoom_in); context->addWidget(zoom_fit);
    context->addWidget(undo); context->addWidget(redo); context->addWidget(save);
    root->addWidget(context_bar);

    auto* content = new QSplitter(Qt::Horizontal, this);
    content_splitter_ = content;
    content->setObjectName("annotationContentSplitter");
    auto* samples_panel = new QFrame(content);
    samples_panel->setObjectName("annotationSamplesPanel");
    samples_panel->setMinimumWidth(0);
    auto* samples_layout = new QVBoxLayout(samples_panel);
    samples_layout->setContentsMargins(ThemeTokens::Space2, ThemeTokens::Space2,
                                       ThemeTokens::Space2, ThemeTokens::Space2);
    samples_layout->setSpacing(ThemeTokens::Space1);
    samples_title_ = new QLabel(tr("SAMPLES"), samples_panel);
    samples_title_->setProperty("eyebrow", true);
    samples_layout->addWidget(samples_title_);
    quality_ = new QLabel(samples_panel);
    quality_->setObjectName("annotationQualitySummary");
    quality_->setProperty("meta", true);
    quality_->setWordWrap(true);
    quality_->hide();
    samples_layout->addWidget(quality_);
    images_ = new SampleBrowser(samples_panel);
    images_->setIconSize(QSize(56, 42));
    images_->setObjectName("annotationImageList");
    samples_layout->addWidget(images_->filter());
    samples_layout->addWidget(images_, 1);

    auto* viewport_panel = new QFrame(content);
    viewport_panel->setObjectName("annotationViewportPanel");
    auto* viewport_layout = new QVBoxLayout(viewport_panel);
    viewport_layout->setContentsMargins(0, 0, 0, 0);
    viewport_layout->setSpacing(0);

    auto* tools_panel = new QFrame(viewport_panel);
    tools_panel->setObjectName("annotationToolBar");
    auto* tools = new QHBoxLayout(tools_panel);
    tools->setContentsMargins(ThemeTokens::Space2, ThemeTokens::Space1,
                              ThemeTokens::Space2, ThemeTokens::Space1);
    tools->setSpacing(ThemeTokens::Space1);
    auto* pan = make_icon_button(tools_panel, "pan", tr("Select and pan"),
                                 "segmentationPanButton", true);
    auto* transform_region = make_icon_button(
        tools_panel, "move", tr("Transform region"),
        "segmentationTransformRegionButton", true);
    QToolButton* brush = make_icon_button(tools_panel, "brush", tr("Brush"),
                              "segmentationBrushButton", true);
    auto* eraser = make_icon_button(tools_panel, "eraser", tr("Eraser"),
                                    "segmentationEraserButton", true);
    auto* rectangle = make_icon_button(tools_panel, "rectangle", tr("Rectangle"),
                                       "segmentationRectangleButton", true);
    auto* ellipse = make_icon_button(tools_panel, "ellipse", tr("Ellipse"),
                                     "segmentationEllipseButton", true);
    auto* polygon = make_icon_button(tools_panel, "polygon", tr("Polygon"),
                                     "segmentationPolygonButton", true);
    auto* smart = new AnnotationToolGroupButton(tools_panel, "smart", tr("Smart annotation"));
    smart->setObjectName("segmentationSmartTool");
    QToolButton* smart_button = smart;
    auto* fill = make_icon_button(tools_panel, "fill", tr("Fill"),
                                  "segmentationFillButton", true);
    auto* eyedropper = make_icon_button(tools_panel, "pick", tr("Pick class"),
                                        "segmentationPickButton", true);
    pan->setChecked(true);
    auto* tool_group = new QButtonGroup(tools_panel);
    tool_group->setExclusive(true);
    for (auto* tool : {
             pan, transform_region, brush, eraser, rectangle, ellipse, polygon,
             smart_button, fill, eyedropper})
        tool_group->addButton(tool);
    pan->setToolTip(tr("Pan (Alt+S)"));
    transform_region->setToolTip(
        tr("Transform region · double-click a region to edit (Alt+M)"));
    brush->setToolTip(tr("Brush (Alt+B)"));
    polygon->setToolTip(tr("Polygon (Alt+P)"));
    rectangle->setToolTip(tr("Rectangle (Alt+R)"));
    ellipse->setToolTip(tr("Ellipse (Alt+O)"));
    eraser->setToolTip(tr("Eraser (Alt+E)"));
    fill->setToolTip(tr("Fill (Alt+F)"));
    eyedropper->setToolTip(tr("Pick class (Alt+I)"));
    pan->setAccessibleName(tr("Pan annotation canvas"));
    transform_region->setAccessibleName(
        tr("Transform selected connected mask region"));
    brush->setAccessibleName(tr("Brush annotation tool"));
    polygon->setAccessibleName(tr("Polygon annotation tool"));
    rectangle->setAccessibleName(tr("Rectangle annotation tool"));
    ellipse->setAccessibleName(tr("Ellipse annotation tool"));
    eraser->setAccessibleName(tr("Eraser annotation tool"));
    fill->setAccessibleName(tr("Fill annotation tool"));
    eyedropper->setAccessibleName(tr("Pick annotation class"));
    brush_size_slider_ = new QSlider(Qt::Horizontal, tools_panel); brush_size_slider_->setObjectName("annotationBrushSizeSlider"); brush_size_slider_->setRange(2, 100); brush_size_slider_->setValue(18); brush_size_slider_->setMaximumWidth(90);
    auto* size_value = new QLabel(tr("18 px"), tools_panel); size_value->setObjectName("annotationBrushSizeValue"); size_value->setMinimumWidth(38);
    tools->addWidget(pan); tools->addWidget(transform_region); tools->addWidget(brush); tools->addWidget(eraser);
    tools->addWidget(rectangle); tools->addWidget(ellipse);
    tools->addWidget(polygon); tools->addWidget(smart); tools->addWidget(fill);
    tools->addWidget(eyedropper); tools->addStretch();
    brush_size_caption_ = new QLabel(tr("Size"), tools_panel);
    tools->addWidget(brush_size_caption_); tools->addWidget(brush_size_slider_); tools->addWidget(size_value);
    viewport_layout->addWidget(tools_panel);

    auto* layers_panel = new QFrame(viewport_panel);
    layers_panel->setObjectName("annotationLayerBar");
    auto* layers = new QHBoxLayout(layers_panel);
    layers->setContentsMargins(10, 5, 10, 5);
    layers->setSpacing(10);
    annotation_layer_ = new QCheckBox(tr("Annotation"), layers_panel);
    annotation_layer_->setObjectName("annotationLayerCheck"); annotation_layer_->setChecked(true);
    annotation_layer_->setToolTip(tr("Show or hide the editable annotation overlay."));
    mask_layer_ = new QCheckBox(tr("Mask"), layers_panel);
    mask_layer_->setObjectName("maskLayerCheck"); mask_layer_->setChecked(true);
    prediction_layer_ = new QCheckBox(tr("Inference"), layers_panel);
    prediction_layer_->setObjectName("predictionLayerCheck"); prediction_layer_->setChecked(true);
    heatmap_layer_ = new QCheckBox(tr("Heatmap"), layers_panel);
    heatmap_layer_->setObjectName("heatmapLayerCheck"); heatmap_layer_->setChecked(false);
    opacity_slider_ = new QSlider(Qt::Horizontal, layers_panel);
    opacity_slider_->setObjectName("overlayOpacitySlider"); opacity_slider_->setRange(10, 100); opacity_slider_->setValue(42); opacity_slider_->setMaximumWidth(120);
    layer_caption_ = new QLabel(tr("SHOW"), layers_panel); layer_caption_->setProperty("eyebrow", true);
    auto* opacity_value = new QLabel(tr("42%"), layers_panel); opacity_value->setObjectName("overlayOpacityValue"); opacity_value->setMinimumWidth(34);
    opacity_caption_ = new QLabel(tr("Opacity"), layers_panel);
    layers->addWidget(layer_caption_); layers->addWidget(annotation_layer_); layers->addWidget(prediction_layer_);
    layers->addWidget(heatmap_layer_); layers->addWidget(mask_layer_);
    layers->addStretch(); layers->addWidget(opacity_caption_); layers->addWidget(opacity_slider_); layers->addWidget(opacity_value);
    viewport_layout->addWidget(layers_panel);
    canvas_ = new MaskCanvas(viewport_panel);
    roi_editor = new RoiEditor(canvas_, [this] { return canvas_->image_target(); }, tools, layers, tool_group, true);
    roi_editor->set_browser(browser());
    images_->visibility_changed = [this] { roi_editor->refresh_actions(); };
    connect(roi_editor->tool, &QToolButton::toggled, this, [this](bool selected) {
        if (!selected) { return; }
        canvas_->set_tool(AnnotationTool::Pan);
        state_->setText(tr("ROI · Drag to draw, move or resize"));
    });
    canvas_->setMinimumWidth(560);
    canvas_->set_brush_size(18);
    canvas_->set_overlay_opacity(opacity_slider_->value() / 100.0);
    canvas_->set_tool(AnnotationTool::Pan);
    viewport_layout->addWidget(canvas_, 1);
    viewport_layout->addWidget(new AnnotationImageInfo(canvas_,
        [this] { return canvas_->source_image().size(); },
        [this](const QPoint& point) { return canvas_->image_point(point); }));
    roi_editor->install_preview(viewport_layout, [this] { return canvas_->source_image(); },
        [this] { return canvas_->annotation_overlay(); },
        [this] { return opacity_slider_->value() / 100.0; });

    QTabWidget* tabs = inspector ? inspector : new QTabWidget(content);
    tabs->setObjectName("segmentationAnnotationInspector");
    tabs->setMinimumWidth(0);
    const AnnotationResultPage result_page = annotation_results_page(
        tabs,
        "segmentationAnnotationResultsPage",
        "segmentationAnnotationResultDetails",
        nullptr,
        "segmentationAnnotationConfusionMatrix");
    result_details_ = result_page.details;
    confusion_matrix_ = result_page.matrix;

    content->addWidget(samples_panel); content->addWidget(viewport_panel); content->addWidget(tabs);
    content->setCollapsible(0, true); content->setCollapsible(1, false); content->setCollapsible(2, true);
    content->setStretchFactor(0, 0); content->setStretchFactor(1, 1); content->setStretchFactor(2, 0);
    content->setSizes({210, 740, 360});
    root->addWidget(content, 1);
    connect(toggle_samples, &QToolButton::toggled, this, [this](bool shown) {
        set_side_panel_width(0, shown, 210);
    });
    connect(toggle_classes, &QToolButton::toggled, this, [this](bool shown) {
        set_side_panel_width(2, shown, 360);
    });
    connect(previous, &QToolButton::clicked, this, [this] { images_->move_visible(-1); });
    connect(next, &QToolButton::clicked, this, [this] { images_->move_visible(1); });
    auto select_tool = [this](AnnotationTool tool) {
        canvas_->set_tool(tool);
        canvas_->setFocus(Qt::ShortcutFocusReason);
        if (tool == AnnotationTool::TransformSelection) {
            state_->setText(
                tr("Transform · double-click a region, then drag its body or handles"));
        } else {
            state_->setText(canvas_->is_dirty()
                ? tr("Mask has unsaved changes")
                : tr("Ready"));
        }
    };
    connect(pan, &QToolButton::clicked, canvas_, [select_tool] { select_tool(AnnotationTool::Pan); });
    connect(transform_region, &QToolButton::clicked, canvas_, [select_tool] {
        select_tool(AnnotationTool::TransformSelection);
    });
    connect(brush, &QToolButton::clicked, canvas_, [select_tool] { select_tool(AnnotationTool::Brush); });
    connect(polygon, &QToolButton::clicked, canvas_, [this] {
        canvas_->set_tool(AnnotationTool::Polygon);
        canvas_->setFocus(Qt::ShortcutFocusReason);
        state_->setText(tr("Polygon · Right-click/Enter finish · Esc cancel"));
    });
    connect(rectangle, &QToolButton::clicked, canvas_, [select_tool] { select_tool(AnnotationTool::Rectangle); });
    connect(ellipse, &QToolButton::clicked, canvas_, [select_tool] {
        select_tool(AnnotationTool::Ellipse);
    });
    QAction* threshold = smart->add_tool("thresholdAction", tr("Dual threshold (Alt+T)"),
        tr("Threshold"), IconProvider::icon("threshold"), [this] {
        canvas_->set_tool(AnnotationTool::ThresholdRoi);
        canvas_->setFocus(Qt::ShortcutFocusReason);
        state_->setText(tr("Dual threshold · drag an ROI to preview"));
    });
    smart->add_tool("grabCutAction", tr("GrabCut"), tr("GC"), IconProvider::icon("grabcut"), [this] {
        canvas_->set_tool(AnnotationTool::GrabCutRoi);
        canvas_->setFocus(Qt::ShortcutFocusReason);
        state_->setText(tr("GrabCut · drag a rectangle to preview"));
    });
    connect(eraser, &QToolButton::clicked, canvas_, [select_tool] { select_tool(AnnotationTool::Eraser); });
    connect(fill, &QToolButton::clicked, canvas_, [select_tool] { select_tool(AnnotationTool::Fill); });
    connect(eyedropper, &QToolButton::clicked, canvas_, [select_tool] { select_tool(AnnotationTool::Pick); });
    connect(zoom_out, &QToolButton::clicked, canvas_, [this] { canvas_->zoom_by(1.0 / 1.2); });
    connect(zoom_in, &QToolButton::clicked, canvas_, [this] { canvas_->zoom_by(1.2); });
    connect(zoom_fit, &QToolButton::clicked, canvas_, [this] { canvas_->reset_view(); });
    canvas_->zoom_changed = [zoom_value](int value) { zoom_value->setText(QString::number(value) + "%"); };
    canvas_->undo_state_changed = [undo, redo](bool can_undo, bool can_redo) {
        undo->setEnabled(can_undo);
        redo->setEnabled(can_redo);
    };
    connect(undo, &QToolButton::clicked, canvas_, [this] { canvas_->undo(); });
    connect(redo, &QToolButton::clicked, canvas_, [this] { canvas_->redo(); });
    connect(save, &QToolButton::clicked, this, [this] { save_current(); });
    connect(annotation_layer_, &QCheckBox::toggled, canvas_, [this](bool visible) { canvas_->set_overlay_visible(visible); roi_editor->refresh_preview(); });
    connect(mask_layer_, &QCheckBox::toggled, canvas_, [this](bool visible) { canvas_->set_mask_visible(visible); });
    connect(prediction_layer_, &QCheckBox::toggled, canvas_, [this](bool visible) { canvas_->set_prediction_visible(visible); });
    connect(heatmap_layer_, &QCheckBox::toggled, canvas_, [this](bool visible) { canvas_->set_heatmap_visible(visible); });
    connect(opacity_slider_, &QSlider::valueChanged, canvas_, [this, opacity_value](int value) { canvas_->set_overlay_opacity(value / 100.0); roi_editor->refresh_preview(); opacity_value->setText(QString::number(value) + "%"); });
    connect(brush_size_slider_, &QSlider::valueChanged, canvas_, [this, size_value](int value) { canvas_->set_brush_size(value); size_value->setText(tr("%1 px").arg(value)); });
    canvas_->polygon_active_changed = [this](bool active) {
        state_->setText(active
            ? tr("Polygon · Right-click/Enter finish · Esc cancel")
            : canvas_->is_dirty()
                ? tr("Mask has unsaved changes")
                : tr("Ready"));
    };
    canvas_->threshold_roi_selected = [this](const QRect& roi, const QImage& image) {
        if (!canvas_->edit_threshold(roi, image, threshold_low_, threshold_high_,
                                     threshold_outside_, remember_thresholds_)) {
            state_->setText(tr("Dual-threshold ROI cancelled"));
        }
    };
    canvas_->grabcut_roi_selected = [this](const QRect& roi, const QImage& image) {
        canvas_->edit_grabcut(roi, image);
    };
    images_->current_requested = [this](int index, const QString&) {
        if (index == current_index_) return true;
        if (!confirm_transition()) return false;
        load_index(index);
        return current_index_ == index;
    };
    images_->split_requested = [this](const std::vector<std::string>& ids,
                                      const std::string& value) {
        if (sample_split_requested && !ids.empty()) sample_split_requested(ids, value);
    };
    images_->extend_context_menu = [this](QMenu& menu, const std::vector<std::string>& ids) {
        auto* empty = menu.addAction(tr("Set as empty"));
        empty->setObjectName("annotationSetAsEmptyAction");
        connect(empty, &QAction::triggered, this, [this, ids] { set_selected_empty(ids); });
    };
    canvas_->dirty_changed = [this](bool dirty) {
        state_->setText(dirty ? tr("Mask has unsaved changes") : tr("Mask saved"));
    };
    auto add_shortcut = [this](const QKeySequence& sequence, QAbstractButton* button) {
        auto* shortcut = new QShortcut(sequence, this);
        shortcut->setContext(Qt::WidgetWithChildrenShortcut);
        shortcut->setAutoRepeat(false);
        connect(shortcut, &QShortcut::activated, button, &QAbstractButton::click);
    };
    add_shortcut(QKeySequence("Alt+S"), pan);
    add_shortcut(QKeySequence("Alt+M"), transform_region);
    add_shortcut(QKeySequence("Alt+B"), brush);
    add_shortcut(QKeySequence("Alt+P"), polygon);
    add_shortcut(QKeySequence("Alt+R"), rectangle);
    add_shortcut(QKeySequence("Alt+O"), ellipse);
    auto* threshold_shortcut = new QShortcut(QKeySequence("Alt+T"), this);
    threshold_shortcut->setContext(Qt::WidgetWithChildrenShortcut);
    threshold_shortcut->setAutoRepeat(false);
    connect(threshold_shortcut, &QShortcut::activated, threshold, &QAction::trigger);
    add_shortcut(QKeySequence("Alt+E"), eraser);
    add_shortcut(QKeySequence("Alt+F"), fill);
    add_shortcut(QKeySequence("Alt+I"), eyedropper);
    add_shortcut(QKeySequence::Undo, undo);
    add_shortcut(QKeySequence::Redo, redo);
    auto* fit_shortcut = new QShortcut(QKeySequence("0"), this);
    fit_shortcut->setContext(Qt::WidgetWithChildrenShortcut);
    connect(fit_shortcut, &QShortcut::activated, zoom_fit, &QAbstractButton::click);
    UiMetrics::apply_semantic_metrics(this);
    update_layer_controls();
}

void SegmentationAnnotationWidget::set_side_panel_width(
    int index, bool shown, int preferred_width)
{
    if (!content_splitter_) return;
    auto sizes = content_splitter_->sizes();
    if (sizes.size() != 3) return;
    sizes[index] = shown ? preferred_width : 0;
    content_splitter_->setSizes(sizes);
}

void SegmentationAnnotationWidget::apply_responsive_layout(bool force) {
    if (!content_splitter_ || !toggle_samples_ || !toggle_classes_) return;
    const int available_width = width();
    const int mode = available_width < 980
        ? 2
        : (available_width < 1120 ||
           (current_image_portrait_ && available_width < 1500))
            ? 1
            : 0;
    if (!force && mode == responsive_layout_mode_) return;
    responsive_layout_mode_ = mode;

    const bool show_samples = toggle_samples_->isChecked();
    const bool show_classes = toggle_classes_->isChecked();
    const int center_width = std::max(
        560, available_width - (show_samples ? 210 : 0) -
                 (show_classes ? 360 : 0));
    content_splitter_->setSizes({
        show_samples ? 210 : 0,
        center_width,
        show_classes ? 360 : 0});
    content_splitter_->setProperty(
        "responsiveMode",
        mode == 0 ? "wide" : mode == 1 ? "narrow" : "compact");
}

void SegmentationAnnotationWidget::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    const bool compact = event->size().width() < 900;
    if (state_) state_->setVisible(!compact);
    if (brush_size_caption_) brush_size_caption_->setVisible(!compact);
    if (layer_caption_) layer_caption_->setVisible(!compact);
    if (opacity_caption_) opacity_caption_->setVisible(!compact);
    if (brush_size_slider_)
        brush_size_slider_->setMaximumWidth(compact ? 56 : 90);
    if (opacity_slider_)
        opacity_slider_->setMaximumWidth(compact ? 72 : 120);
    if (annotation_layer_)
        annotation_layer_->setText(compact ? tr("Ann.") : tr("Annotation"));
    if (prediction_layer_)
        prediction_layer_->setText(compact ? tr("Pred.") : tr("Inference"));
    if (heatmap_layer_)
        heatmap_layer_->setText(compact ? tr("Heat") : tr("Heatmap"));
    if (mask_layer_)
        mask_layer_->setText(tr("Mask"));
    if (images_)
        images_->setIconSize(
            compact ? QSize(40, 30) : QSize(56, 42));
    apply_responsive_layout();
    update_context_label();
}

void SegmentationAnnotationWidget::set_task_dataset(
    const std::vector<TaskSampleBinding>& samples)
{
    if (!confirm_transition()) {
        return;
    }
    current_index_ = -1;
    sample_bindings_.clear();
    display_names_.clear();
    std::vector<SampleBrowserEntry> entries;
    for (int sample_index = 0;
         sample_index < static_cast<int>(samples.size());
         ++sample_index) {
        const TaskSampleBinding& sample = samples[static_cast<size_t>(sample_index)];
        if (!annotation_sample_visible(sample)) {
            continue;
        }
        const SampleBrowserEntry entry = annotation_sample_entry(
            sample, sample_index, static_cast<int>(entries.size()));
        entries.push_back(entry);
        const QString display_name = entry.display_name;
        sample_bindings_.push_back(sample);
        display_names_.push_back(display_name);
    }
    images_->set_entries(entries);
    refresh_sample_status();
    if (sample_bindings_.empty()) {
        roi_editor->set_sample({}, {});
        canvas_->clear();
        context_->setText(tr("No dataset selected"));
        context_->setToolTip({});
        state_->setText(tr("No valid imported images are connected."));
        refresh_inference_layers();
    } else if (current_index_ < 0) {
        load_index(images_->current_source_index());
    }
}

void SegmentationAnnotationWidget::refresh_samples(
    const std::vector<TaskSampleBinding>& samples,
    const std::vector<std::string>& reload_sample_ids)
{
    bool reload_current = false;
    for (size_t index = 0; index < sample_bindings_.size(); ++index) {
        auto& displayed = sample_bindings_[index];
        const auto source = std::find_if(samples.begin(), samples.end(),
            [&](const auto& sample) { return sample.sample_id == displayed.sample_id; });
        if (source == samples.end()) continue;
        displayed = *source;
        reload_current = reload_current || (static_cast<int>(index) == current_index_ &&
            std::find(reload_sample_ids.begin(), reload_sample_ids.end(), displayed.sample_id) != reload_sample_ids.end());
    }
    if (reload_current) load_index(current_index_);
    refresh_sample_status();
    update_context_label();
}

void SegmentationAnnotationWidget::set_inference_result(
    std::function<const InferenceResultSet*()> current_result, const QHash<int, QString>& model_classes,
    const std::vector<jocelin::model::ModelClass>& model_schema,
    const std::vector<AnnotationClass>& task_classes) {
    current_result_ = std::move(current_result);
    prediction_class_names_ = model_classes;
    prediction_model_schema_ = model_schema;
    prediction_task_classes_ = task_classes;
    refresh_inference_layers();
}

void SegmentationAnnotationWidget::refresh_inference_layers() {
    if (result_details_) {
        result_details_->setText(tr("No inference result for this image."));
    }
    if (confusion_matrix_) {
        confusion_matrix_->hide();
    }
    if (!canvas_ || current_index_ < 0 || current_index_ >= static_cast<int>(sample_bindings_.size()) ||
        sample_bindings_[static_cast<size_t>(current_index_)].image_paths.empty()) {
        if (canvas_) {
            canvas_->set_prediction_overlay({});
            canvas_->set_heatmap_overlay({});
            canvas_->set_mask_overlay({});
        }
        update_layer_controls();
        return;
    }
    canvas_->set_prediction_overlay({});
    canvas_->set_heatmap_overlay({});
    const TaskSampleBinding& sample = sample_bindings_[static_cast<size_t>(current_index_)];
    const auto* result = current_result_ ? current_result_() : nullptr;
    if (result) {
        for (const auto& reference : result->samples) {
            const auto* value = std::get_if<jocelin::result::sg::SgResult>(&reference.result);
            if (!value || reference.source_sample_id != sample.sample_id ||
                QFileInfo(QString::fromStdString(value->image_path)).absoluteFilePath() !=
                    QFileInfo(QString::fromStdString(sample.image_paths.front())).absoluteFilePath()) {
                continue;
            }
            if (result_details_) {
                const QString unavailable = QStringLiteral("—");
                result_details_->setText(
                    tr("Confidence: %1\nPredicted area: %2 px\n%3: %4\nPrecision: %5\nRecall: %6\nF1: %7")
                        .arg(value->metrics.prediction.confidence_count ? QString::number(value->mean_confidence, 'f', 4) : unavailable)
                        .arg(value->predicted_area)
                        .arg(tr("Mean IoU"))
                        .arg(value->metrics.available ? QString::number(value->metrics.mean_iou, 'f', 4) : unavailable)
                        .arg(value->metrics.available ? QString::number(value->metrics.precision, 'f', 4) : unavailable)
                        .arg(value->metrics.available ? QString::number(value->metrics.recall, 'f', 4) : unavailable)
                        .arg(value->metrics.available ? QString::number(value->metrics.f1, 'f', 4) : unavailable));
            }
            if (confusion_matrix_) {
                const auto& matrix = value->metrics.confusion_matrix;
                if (value->metrics.available && !matrix.empty()) {
                    const size_t class_count = matrix.size();
                    QStringList class_names;
                    if (prediction_model_schema_.size() == class_count) {
                        for (const auto& value_class : prediction_model_schema_) {
                            class_names.push_back(QString::fromStdString(value_class.name));
                        }
                    } else {
                        for (size_t index = 0; index < class_count; ++index) {
                            class_names.push_back(prediction_class_names_.value(
                                static_cast<int>(index), tr("Class %1").arg(static_cast<int>(index))));
                        }
                    }
                    populate_confusion_matrix_table(confusion_matrix_, matrix, class_names, class_names);
                    confusion_matrix_->show();
                } else {
                    confusion_matrix_->hide();
                }
            }
            canvas_->set_prediction_overlay(prediction_overlay_from_result(
                                                *value, prediction_model_schema_, prediction_task_classes_),
                                            present_result(*value, prediction_class_names_));
            if (!value->result_name.empty() && !value->save_dir.empty()) {
                canvas_->set_heatmap_overlay(QImage(QDir(QString::fromStdString(value->save_dir))
                    .filePath(QString::fromStdString(value->result_name) + "_heatmap.png")));
            }
            break;
        }
    }
    const QImage training_mask(QString::fromStdString(sample.training_mask_path));
    canvas_->set_mask_overlay(neutral_mask_overlay(training_mask));
    update_layer_controls();
}

void SegmentationAnnotationWidget::update_layer_controls() {
    if (!prediction_layer_ || !heatmap_layer_ || !mask_layer_ || !canvas_) return;
    prediction_layer_->setEnabled(canvas_->has_prediction_overlay());
    prediction_layer_->setToolTip(prediction_layer_->isEnabled() ? QString{} : tr("No inference mask is available for this image."));
    heatmap_layer_->setEnabled(canvas_->has_heatmap_overlay());
    heatmap_layer_->setToolTip(heatmap_layer_->isEnabled() ? QString{} : tr("No heatmap is available for this image."));
    mask_layer_->setEnabled(canvas_->has_mask_overlay());
    mask_layer_->setToolTip(mask_layer_->isEnabled()
        ? tr("Show or hide the training exclusion mask.")
        : tr("No training exclusion mask is configured for this image."));
}

void SegmentationAnnotationWidget::refresh_sample_status() {
    if (!images_ || !samples_title_) return;
    int annotated = 0;
    int quality_issues = 0;
    for (int row = 0; row < images_->count(); ++row) {
        auto* item = images_->item(row);
        const auto* sample = row < static_cast<int>(sample_bindings_.size())
            ? &sample_bindings_[static_cast<size_t>(row)]
            : nullptr;
        const QString annotation_state = sample
            ? QString::fromStdString(sample->annotation_state)
            : QStringLiteral("unannotated");
        const bool issue = sample &&
            !sample->quality_issues.empty();
        QString state = tr("Not annotated");
        if (annotation_state == QStringLiteral("annotated"))
            state = tr("Annotated");
        const bool complete =
            annotation_state == QStringLiteral("annotated");
        annotated += complete ? 1 : 0;
        quality_issues += issue ? 1 : 0;
        const int image_count = sample ? static_cast<int>(sample->image_paths.size()) : 1;
        QString marker;
        if (complete && !issue)
            marker = QStringLiteral("  ✓");
        else if (issue)
            marker = QStringLiteral("  !");

        const QString display_name = display_names_.value(row);
        const QString browser_name =
            display_name +
            (image_count > 1
                ? tr("  +%1").arg(image_count - 1)
                : QString{}) +
            marker;
        const QString split_state = sample ? split_label(sample->split) : QString{};
        images_->update_entry_state(
            row,
            browser_name,
            state,
            split_state,
            sample ? sample_image_tooltip(display_name, *sample, state) : QString{});
        item->setForeground(QColor("#173F46"));
    }
    samples_title_->setText(
        tr("SAMPLES · %1/%2")
            .arg(annotated)
            .arg(images_->count()));
    samples_title_->setToolTip(
        tr("%1 of %2 samples have valid supervised targets (including background-only)")
            .arg(annotated)
            .arg(images_->count()));
    if (quality_) {
        quality_->setVisible(quality_issues > 0);
        quality_->setText(quality_issues == 1
            ? tr("1 mask needs review")
            : tr("%1 masks need review").arg(quality_issues));
        quality_->setProperty("qualityState", "warning");
        quality_->style()->unpolish(quality_);
        quality_->style()->polish(quality_);
    }
}

bool SegmentationAnnotationWidget::confirm_transition() {
    return studio::confirm_transition(this, canvas_ && canvas_->is_dirty(), annotation_auto_save(),
        [this] { return save_current(); },
        [this] { load_index(current_index_); });
}

void SegmentationAnnotationWidget::load_index(int index) {
    if (index < 0) {
        current_index_ = -1;
        canvas_->clear();
        roi_editor->set_sample({}, {});
        context_->clear();
        context_->setToolTip({});
        state_->setText(tr("No matching samples"));
        refresh_inference_layers();
        return;
    }
    if (index >= static_cast<int>(sample_bindings_.size()) ||
        sample_bindings_[static_cast<size_t>(index)].image_paths.empty()) {
        load_index(-1);
        return;
    }
    const TaskSampleBinding& sample = sample_bindings_[static_cast<size_t>(index)];
    const QString path = QString::fromStdString(sample.image_paths.front());
    QString error;
    if (!canvas_->load(path, {}, &error)) {
        load_index(-1);
        state_->setText(error);
        if (status) { status(error); }
        return;
    }
    canvas_->apply_mask(segmentation_annotation_image(sample), false);
    current_index_ = index;
    roi_editor->set_sample(sample.sample_id, canvas_->mask_image().size());
    const QSize dimensions = QImageReader(path).size();
    const bool portrait = dimensions.isValid() &&
        dimensions.height() > dimensions.width() * 11 / 10;
    if (portrait != current_image_portrait_) {
        current_image_portrait_ = portrait;
        apply_responsive_layout();
    }
    if (images_->current_source_index() != index)
        images_->set_current_source_index(index);
    roi_editor->refresh_actions();
    refresh_inference_layers();
    update_context_label();
    state_->setText(tr("Ready"));
}

void SegmentationAnnotationWidget::update_context_label() {
    if (!context_ || current_index_ < 0 ||
        current_index_ >= static_cast<int>(sample_bindings_.size())) {
        return;
    }
    const TaskSampleBinding& sample = sample_bindings_[static_cast<size_t>(current_index_)];
    if (sample.image_paths.empty()) {
        return;
    }
    const QString path = QString::fromStdString(sample.image_paths.front());
    const QSize dimensions = QImageReader(path).size();
    const QString concise =
        tr("%1 / %2  |  %3  |  %4 × %5")
            .arg(current_index_ + 1)
            .arg(static_cast<int>(sample_bindings_.size()))
            .arg(display_names_.value(current_index_))
            .arg(dimensions.width())
            .arg(dimensions.height());
    context_->setText(concise);
    context_->setToolTip(
        images_ && images_->item(current_index_)
            ? images_->item(current_index_)->toolTip()
            : QString{});
}

void SegmentationAnnotationWidget::set_selected_empty(const std::vector<std::string>& ids) {
    if (!samples_empty_requested) return;
    if (QMessageBox::question(this, tr("Set as empty"),
            tr("Confirm %1 sample(s) as pure background? Their foreground annotation will be cleared.")
                .arg(static_cast<int>(ids.size())),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
        return;
    samples_empty_requested(ids);
}

bool SegmentationAnnotationWidget::save_current() {
    if (current_index_ < 0) {
        return false;
    }
    if (!canvas_->is_dirty()) {
        return true;
    }
    if (!save_mask || !save_mask(
            sample_bindings_[static_cast<size_t>(current_index_)].sample_id, canvas_->mask_image())) {
        return false;
    }
    canvas_->mark_saved();
    refresh_sample_status();
    update_context_label();
    state_->setText(tr("Annotation updated"));
    if (status) status(state_->text());
    return true;
}

} // namespace studio
