#include "modules/task/ui/annotation/editors/mask_canvas.h"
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
#include <QMessageBox>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPolygon>
#include <QPushButton>
#include <QSaveFile>
#include <QSpinBox>
#include <QStyle>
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

constexpr QColor kStrokePreviewColor(244, 198, 106, 135);

void remap_mask_labels(QImage& mask, const std::vector<int>& labels) {
    for (int y = 0; y < mask.height(); ++y) {
        uchar* pixels = mask.scanLine(y);
        for (int x = 0; x < mask.width(); ++x) {
            pixels[x] = static_cast<uchar>(std::max(0, labels.at(pixels[x])));
        }
    }
}

class MaskCommand final : public QUndoCommand {
public:
    MaskCommand(MaskCanvas* canvas, QImage before, QImage after)
        : canvas_(canvas), before_(std::move(before)), after_(std::move(after)) {}
    void undo() override { canvas_->apply_mask(before_, true); }
    void redo() override { canvas_->apply_mask(after_, true); }
    void remap_class_labels(const std::vector<int>& labels) {
        remap_mask_labels(before_, labels);
        remap_mask_labels(after_, labels);
    }
private:
    MaskCanvas* canvas_;
    QImage before_;
    QImage after_;
};

bool matches_intervals(double value,
                       const std::vector<jocelin::geo::Interval>& intervals) {
    return std::any_of(intervals.begin(), intervals.end(),
                       [value](const auto& interval) {
                           return interval.contains(value);
                       });
}

class ThresholdDialog final : public QDialog {
public:
    ThresholdDialog(const QImage& roi, int& low_threshold, int& high_threshold,
                    bool& keep_outside, bool& remember, QWidget* parent = nullptr)
        : QDialog(parent), source_(roi.convertToFormat(QImage::Format_Grayscale8))
    {
        setWindowTitle(tr("Dual-threshold binarization"));
        setWindowFlag(Qt::WindowContextHelpButtonHint, false);
        setModal(true);
        setMinimumWidth(440);
        auto* root = new QVBoxLayout(this);
        QLabel* introduction = new QLabel(
            tr("Preview the selected ROI, then confirm how pixels are assigned to the current class."),
            this);
        introduction->setWordWrap(true);
        QToolButton* help = new QToolButton(this);
        help->setObjectName("thresholdHelp");
        help->setIcon(style()->standardIcon(QStyle::SP_MessageBoxQuestion));
        help->setAutoRaise(true);
        help->setAccessibleName(tr("Threshold help"));
        help->setToolTip(tr("Selected pixels become the current class; other pixels inside the ROI become background. "
                            "Cancel leaves the mask unchanged."));
        QHBoxLayout* header = new QHBoxLayout;
        header->addWidget(introduction, 1);
        header->addWidget(help, 0, Qt::AlignTop);
        root->addLayout(header);
        preview_ = new QLabel(this);
        preview_->setObjectName("thresholdPreview");
        preview_->setProperty("imagePreview", true);
        preview_->setAlignment(Qt::AlignCenter);
        preview_->setMinimumHeight(220);
        root->addWidget(preview_, 1);
        auto* form = new QFormLayout;
        low_ = new QSpinBox(this);
        high_ = new QSpinBox(this);
        low_->setObjectName("thresholdLow");
        high_->setObjectName("thresholdHigh");
        low_->setRange(0, 255);
        high_->setRange(0, 255);
        low_->setValue(low_threshold);
        high_->setValue(high_threshold);
        mode_ = new QComboBox(this);
        mode_->setObjectName("thresholdMode");
        mode_->addItem(tr("Keep values inside [low, high]"), false);
        mode_->addItem(tr("Keep values outside [low, high]"), true);
        mode_->setCurrentIndex(keep_outside ? 1 : 0);
        form->addRow(tr("Low threshold"), low_);
        form->addRow(tr("High threshold"), high_);
        form->addRow(tr("Selection"), mode_);
        root->addLayout(form);
        auto* buttons = new QDialogButtonBox(
            QDialogButtonBox::Cancel | QDialogButtonBox::Ok, this);
        apply_button_ = buttons->button(QDialogButtonBox::Ok);
        apply_button_->setText(tr("Apply"));
        QCheckBox* remember_box = new QCheckBox(tr("Keep thresholds and direction"), this);
        remember_box->setObjectName("thresholdRememberParameters");
        remember_box->setToolTip(tr("Reuse these thresholds and inside/outside selection for the next sample."));
        remember_box->setChecked(remember);
        QHBoxLayout* footer = new QHBoxLayout;
        footer->addWidget(remember_box);
        footer->addStretch();
        footer->addWidget(buttons);
        root->addLayout(footer);
        connect(buttons, &QDialogButtonBox::accepted, this,
                [this, remember_box, &low_threshold, &high_threshold, &keep_outside, &remember] {
            remember = remember_box->isChecked();
            low_threshold = remember ? low_->value() : 128;
            high_threshold = remember ? high_->value() : 255;
            keep_outside = remember && keep_outside_range();
            accept();
        });
        connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
        connect(low_, qOverload<int>(&QSpinBox::valueChanged), this,
                [this](int) { refresh_preview(); });
        connect(high_, qOverload<int>(&QSpinBox::valueChanged), this,
                [this](int) { refresh_preview(); });
        connect(mode_, qOverload<int>(&QComboBox::currentIndexChanged), this,
                [this] { refresh_preview(); });
        refresh_preview();
    }

    std::vector<jocelin::geo::Interval> intervals() const {
        return {{static_cast<double>(low_->value()),
                 static_cast<double>(high_->value())}};
    }
    bool keep_outside_range() const { return mode_->currentData().toBool(); }

private:
    void refresh_preview() {
        if (source_.isNull()) return;
        const auto values = intervals();
        const bool valid = values.front().valid();
        apply_button_->setEnabled(valid);
        if (!valid) {
            preview_->clear();
            preview_->setText(tr("Low threshold must not exceed high threshold."));
            return;
        }
        QImage preview(source_.size(), QImage::Format_RGB888);
        const bool outside = keep_outside_range();
        for (int y = 0; y < source_.height(); ++y) {
            const auto* input = source_.constScanLine(y);
            auto* output = preview.scanLine(y);
            for (int x = 0; x < source_.width(); ++x) {
                const int offset = x * 3;
                const bool inside = matches_intervals(input[x], values);
                const uchar value = (outside ? !inside : inside) ? 255 : 0;
                output[offset] = value;
                output[offset + 1] = value;
                output[offset + 2] = value;
            }
        }
        preview_->setPixmap(QPixmap::fromImage(preview).scaled(
            QSize(400, 220), Qt::KeepAspectRatio, Qt::FastTransformation));
    }

    QImage source_;
    QLabel* preview_ = nullptr;
    QSpinBox* low_ = nullptr;
    QSpinBox* high_ = nullptr;
    QComboBox* mode_ = nullptr;
    QPushButton* apply_button_ = nullptr;
};

class GrabCutDialog final : public QDialog {
public:
    GrabCutDialog(const QImage& image, const QRect& roi, QWidget* parent)
        : QDialog(parent), source_(image), roi_(roi)
    {
        setWindowTitle(tr("GrabCut"));
        QVBoxLayout* layout = new QVBoxLayout(this);
        preview_ = new QLabel(this);
        preview_->setAlignment(Qt::AlignCenter);
        preview_->setMinimumSize(400, 220);
        layout->addWidget(preview_);
        QFormLayout* form = new QFormLayout;
        iterations_ = new QSpinBox(this);
        iterations_->setRange(1, 20);
        iterations_->setValue(5);
        form->addRow(tr("Iterations"), iterations_);
        invert_ = new QCheckBox(tr("Invert selection"), this);
        invert_->setObjectName("grabCutInvertSelection");
        invert_->setToolTip(tr("Treat background as the current class and foreground as background."));
        form->addRow(tr("Selection"), invert_);
        layout->addLayout(form);
        QDialogButtonBox* buttons = new QDialogButtonBox(
            QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
        apply_ = buttons->button(QDialogButtonBox::Ok);
        apply_->setText(tr("Apply"));
        QPushButton* refresh = buttons->addButton(tr("Preview"), QDialogButtonBox::ActionRole);
        layout->addWidget(buttons);
        connect(refresh, &QPushButton::clicked, this, [this] { refresh_preview(); });
        connect(iterations_, qOverload<int>(&QSpinBox::valueChanged), this, [this](int) {
            apply_->setEnabled(false);
        });
        connect(invert_, &QCheckBox::toggled, this, [this](bool) {
            if (!foreground_.isNull() && apply_->isEnabled()) {
                foreground_.invertPixels();
                preview_->setPixmap(QPixmap::fromImage(foreground_).scaled(
                    QSize(400, 220), Qt::KeepAspectRatio, Qt::FastTransformation));
            }
        });
        connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
        connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
        refresh_preview();
    }

    QImage foreground() const { return foreground_; }

private:
    void refresh_preview() {
        apply_->setEnabled(false);
        const QRect context = roi_.adjusted(-16, -16, 16, 16).intersected(source_.rect());
        const QImage rgb = source_.copy(context).convertToFormat(QImage::Format_RGB888);
        const QRect local = roi_.translated(-context.topLeft());
        if (local == rgb.rect() || local.width() * local.height() < 5 ||
            rgb.width() * rgb.height() - local.width() * local.height() < 5) {
            preview_->setText(tr("Select a rectangle with foreground and surrounding background."));
            return;
        }
        try {
            cv::Mat input(rgb.height(), rgb.width(), CV_8UC3,
                          const_cast<uchar*>(rgb.constBits()), rgb.bytesPerLine());
            cv::Mat labels, background_model, foreground_model;
            cv::grabCut(input, labels,
                        cv::Rect(local.x(), local.y(), local.width(), local.height()),
                        background_model, foreground_model, iterations_->value(),
                        cv::GC_INIT_WITH_RECT);
            foreground_ = QImage(roi_.size(), QImage::Format_Grayscale8);
            const bool invert = invert_->isChecked();
            for (int y = 0; y < local.height(); ++y) {
                uchar* target = foreground_.scanLine(y);
                const uchar* row = labels.ptr<uchar>(local.y() + y);
                for (int x = 0; x < local.width(); ++x) {
                    const uchar label = row[local.x() + x];
                    const bool is_foreground = label == cv::GC_FGD || label == cv::GC_PR_FGD;
                    target[x] = (is_foreground != invert) ? 255 : 0;
                }
            }
            preview_->setPixmap(QPixmap::fromImage(foreground_).scaled(
                QSize(400, 220), Qt::KeepAspectRatio, Qt::FastTransformation));
            apply_->setEnabled(true);
        } catch (const cv::Exception& error) {
            preview_->setText(QString::fromUtf8(error.what()));
        }
    }

    QImage source_;
    QRect roi_;
    QImage foreground_;
    QLabel* preview_ = nullptr;
    QSpinBox* iterations_ = nullptr;
    QCheckBox* invert_ = nullptr;
    QPushButton* apply_ = nullptr;
};

QColor class_color(int value) {
    static const QColor colors[]{
        QColor(0, 0, 0, 0), QColor(31, 138, 158), QColor(209, 132, 50),
        QColor(69, 140, 99), QColor(195, 70, 85), QColor(91, 102, 173),
        QColor(181, 94, 150), QColor(118, 148, 45)};
    return colors[value % static_cast<int>(std::size(colors))];
}

} // namespace

MaskCanvas::MaskCanvas(QWidget* parent)
    : QWidget(parent), overlay_opacity_(0.34), undo_stack_(new QUndoStack(this)) {
    setObjectName("segmentationMaskCanvas");
    setMinimumSize(280, 160);
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
    update_tool_cursor();
    connect(undo_stack_, &QUndoStack::canUndoChanged, this, [this](bool) {
        if (undo_state_changed) undo_state_changed(can_undo(), can_redo());
    });
    connect(undo_stack_, &QUndoStack::canRedoChanged, this, [this](bool) {
        if (undo_state_changed) undo_state_changed(can_undo(), can_redo());
    });
}

bool MaskCanvas::load(const QString& image_path, const QString& mask_path, QString* error) {
    QImage image(image_path);
    if (image.isNull()) { if (error) *error = tr("Cannot read image: %1").arg(image_path); return false; }
    QImage mask;
    if (QFile::exists(mask_path)) {
        mask = QImage(mask_path).convertToFormat(QImage::Format_Grayscale8);
        if (mask.size() != image.size()) {
            if (error) *error = tr("Mask size does not match image: %1").arg(mask_path);
            return false;
        }
    } else {
        mask = QImage(image.size(), QImage::Format_Grayscale8);
        mask.fill(0);
    }
    return load_images(image, mask, error);
}

bool MaskCanvas::load_images(const QImage& image, const QImage& mask, QString* error) {
    if (image.isNull() || mask.size() != image.size()) {
        if (error) {
            *error = tr("Expected an image and a mask of the same size.");
        }
        return false;
    }
    clear_transform_edit();
    image_ = image.convertToFormat(QImage::Format_RGB888);
    mask_ = mask.convertToFormat(QImage::Format_Grayscale8);
    saved_mask_ = mask_;
    prediction_overlay_ = {};
    result_items_.clear();
    if (result_popup_) {
        result_popup_->close();
    }
    heatmap_overlay_ = {};
    mask_overlay_ = {};
    viewport_.reset();
    pan_.end();
    undo_stack_->clear();
    interaction_.reset();
    stroke_before_ = {};
    stroke_preview_ = {};
    rebuild_overlay();
    update_tool_cursor();
    update();
    if (dirty_changed) dirty_changed(false);
    if (zoom_changed) zoom_changed(zoom_percent());
    if (undo_state_changed) undo_state_changed(false, false);
    return true;
}
bool MaskCanvas::edit_threshold(const QRect& roi, const QImage& image, int& low, int& high,
                                bool& outside, bool& remember) {
    ThresholdDialog dialog(image, low, high, outside, remember, this);
    if (dialog.exec() != QDialog::Accepted) {
        return false;
    }
    apply_threshold_roi(roi, dialog.intervals(), dialog.keep_outside_range());
    return true;
}

void MaskCanvas::edit_grabcut(const QRect& roi, const QImage& image) {
    GrabCutDialog dialog(image, roi, this);
    if (dialog.exec() == QDialog::Accepted) {
        apply_grabcut_roi(roi, dialog.foreground());
    }
}


void MaskCanvas::mark_saved() {
    saved_mask_ = mask_;
    if (dirty_changed) {
        dirty_changed(false);
    }
}

void MaskCanvas::clear() {
    clear_transform_edit();
    image_ = {};
    mask_ = {};
    saved_mask_ = {};
    overlay_ = {};
    prediction_overlay_ = {};
    result_items_.clear();
    if (result_popup_) {
        result_popup_->close();
    }
    heatmap_overlay_ = {};
    mask_overlay_ = {};
    viewport_.reset();
    pan_.end();
    undo_stack_->clear();
    interaction_.reset();
    stroke_before_ = {};
    stroke_preview_ = {};
    brush_cursor_position_.reset();
    update_tool_cursor();
    update();
    if (dirty_changed) dirty_changed(false);
    if (zoom_changed) zoom_changed(zoom_percent());
    if (undo_state_changed) undo_state_changed(false, false);
}

bool MaskCanvas::save(const QString& mask_path, QString* error) {
    if (mask_.isNull()) { if (error) *error = tr("No mask is loaded"); return false; }
    if (!QDir().mkpath(QFileInfo(mask_path).absolutePath())) {
        if (error) *error = tr("Cannot create mask directory"); return false;
    }
    QSaveFile file(mask_path);
    if (!file.open(QIODevice::WriteOnly)) { if (error) *error = file.errorString(); return false; }
    QImageWriter writer(&file, "png");
    if (!writer.write(mask_) || !file.commit()) {
        if (error) *error = writer.errorString().isEmpty() ? file.errorString() : writer.errorString();
        return false;
    }
    mark_saved();
    return true;
}

void MaskCanvas::undo() {
    clear_transform_edit();
    undo_stack_->undo();
}

void MaskCanvas::redo() {
    clear_transform_edit();
    undo_stack_->redo();
}
bool MaskCanvas::can_undo() const { return undo_stack_->canUndo(); }
bool MaskCanvas::can_redo() const { return undo_stack_->canRedo(); }

void MaskCanvas::set_class_display(const QHash<int, QColor>& colors, const QSet<int>& hidden) {
    class_colors_ = colors;
    hidden_class_values_ = hidden;
    rebuild_overlay();
    update();
}

void MaskCanvas::remap_class_labels(const std::vector<int>& labels) {
    clear_transform_edit();
    if (interaction_.painting() && !stroke_before_.isNull()) {
        mask_ = stroke_before_;
    }
    interaction_.reset();
    stroke_before_ = {};
    stroke_preview_ = {};
    for (int index = 0; index < undo_stack_->count(); ++index) {
        // This stack contains only commands created by finish_edit().
        auto* command = const_cast<MaskCommand*>(
            static_cast<const MaskCommand*>(undo_stack_->command(index)));
        command->remap_class_labels(labels);
    }
    remap_mask_labels(mask_, labels);
    remap_mask_labels(saved_mask_, labels);
    rebuild_overlay();
    update();
    if (polygon_active_changed) {
        polygon_active_changed(false);
    }
    if (dirty_changed) {
        dirty_changed(is_dirty());
    }
}

void MaskCanvas::apply_mask(const QImage& mask, bool dirty) {
    mask_ = mask;
    if (!dirty) {
        saved_mask_ = mask;
    }
    rebuild_overlay();
    update();
    if (dirty_changed) {
        dirty_changed(is_dirty());
    }
}

void MaskCanvas::apply_threshold_roi(
    const QRect& requested_roi,
    const std::vector<jocelin::geo::Interval>& intervals,
    bool keep_outside_range)
{
    if (image_.isNull() || mask_.isNull() ||
        intervals.empty() ||
        std::any_of(intervals.begin(), intervals.end(),
                    [](const jocelin::geo::Interval& interval) { return !interval.valid(); })) {
        return;
    }
    const QRect roi = requested_roi.normalized().intersected(image_.rect());
    if (roi.isEmpty()) {
        return;
    }
    const QImage grayscale = image_.convertToFormat(QImage::Format_Grayscale8);
    if (class_value_ == 0) {
        bool has_foreground = false;
        for (int y = roi.top(); y <= roi.bottom() && !has_foreground; ++y) {
            const uchar* row = grayscale.constScanLine(y);
            has_foreground = std::any_of(row + roi.left(), row + roi.right() + 1,
                [&](uchar pixel) { return matches_intervals(pixel, intervals) != keep_outside_range; });
        }
        if (!has_foreground) {
            return;
        }
    }
    const int value = resolve_class();
    if (value <= 0) {
        return;
    }
    const QImage before = mask_;
    for (int y = roi.top(); y <= roi.bottom(); ++y) {
        const uchar* source = grayscale.constScanLine(y);
        uchar* target = mask_.scanLine(y);
        for (int x = roi.left(); x <= roi.right(); ++x) {
            const bool inside = matches_intervals(source[x], intervals);
            const bool selected = keep_outside_range ? !inside : inside;
            target[x] = static_cast<uchar>(selected ? value : 0);
        }
    }
    finish_edit(before);
}

void MaskCanvas::apply_grabcut_roi(const QRect& requested_roi, const QImage& foreground) {
    if (mask_.isNull() || foreground.isNull()) {
        return;
    }
    const QRect roi = requested_roi.normalized();
    if (foreground.size() != roi.size() || !roi.intersects(mask_.rect())) {
        return;
    }
    const QRect clipped = roi.intersected(mask_.rect());
    const QRect source_rect(clipped.topLeft() - roi.topLeft(), clipped.size());
    const QImage input = source_rect == foreground.rect() ? foreground : foreground.copy(source_rect);
    if (input.size() != clipped.size()) {
        return;
    }
    const int value = resolve_class();
    if (value <= 0) {
        return;
    }
    const QImage before = mask_;
    for (int y = 0; y < clipped.height(); ++y) {
        const uchar* source = input.constScanLine(y);
        uchar* target = mask_.scanLine(clipped.y() + y) + clipped.x();
        for (int x = 0; x < clipped.width(); ++x) {
            target[x] = static_cast<uchar>(source[x] ? value : 0);
        }
    }
    finish_edit(before);
}

void MaskCanvas::apply_ellipse(const QRect& requested_roi) {
    if (mask_.isNull()) {
        return;
    }
    const QRect roi = requested_roi.normalized();
    if (roi.isEmpty() || !roi.intersects(mask_.rect())) {
        return;
    }
    const int value = resolve_class();
    if (value <= 0) {
        return;
    }
    const QImage before = mask_;
    QPainter painter(&mask_);
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(value, value, value));
    painter.drawEllipse(roi);
    painter.end();
    finish_edit(before);
}

void MaskCanvas::set_prediction_overlay(const QImage& image,
                                        const QVector<ResultPresentationItem>& items) {
    if (result_popup_) {
        result_popup_->close();
    }
    prediction_overlay_ = image;
    result_items_ = items;
    update();
}

void MaskCanvas::set_heatmap_overlay(const QImage& image) {
    heatmap_overlay_ = image;
    update();
}

void MaskCanvas::set_mask_overlay(const QImage& image) {
    mask_overlay_ = image;
    update();
}

QRectF MaskCanvas::image_target() const {
    const QRect viewport = ImageViewportTransform::fit_viewport(size());
    return viewport_.target_rect(image_.size(), viewport.size()).translated(viewport.topLeft());
}

QPoint MaskCanvas::image_point(const QPoint& widget_point) const {
    const QPointF position = image_position(widget_point);
    if (image_.isNull() || position.x() < 0.0 || position.y() < 0.0 ||
        position.x() >= image_.width() || position.y() >= image_.height())
        return {-1, -1};
    return {static_cast<int>(std::floor(position.x())),
            static_cast<int>(std::floor(position.y()))};
}

QPoint MaskCanvas::annotation_point(const QPoint& widget_point) const {
    if (image_.isNull()) {
        return {-1, -1};
    }
    const QPointF position = image_position(widget_point);
    return {static_cast<int>(std::floor(position.x())),
            static_cast<int>(std::floor(position.y()))};
}

QPointF MaskCanvas::image_position(const QPointF& widget_point) const {
    if (image_.isNull() || image_target().isEmpty()) return {-1.0, -1.0};
    const QRect viewport = ImageViewportTransform::fit_viewport(size());
    return viewport_.map_to_image_unclamped(
        widget_point - QPointF(viewport.topLeft()), image_.size(), viewport.size());
}

QPointF MaskCanvas::widget_position(const QPointF& image_point) const {
    const QRectF target = image_target();
    if (target.isEmpty() || image_.isNull()) return {};
    return {target.left() + image_point.x() * target.width() / image_.width(),
            target.top() + image_point.y() * target.height() / image_.height()};
}

void MaskCanvas::set_tool(AnnotationTool tool) {
    const bool polygon_was_active = interaction_.polygon_active();
    if (interaction_.painting() && !stroke_before_.isNull() &&
        (interaction_.tool() == AnnotationTool::Brush || interaction_.tool() == AnnotationTool::Eraser)) {
        mask_ = stroke_before_;
        rebuild_overlay();
    }
    if (tool != interaction_.tool()) {
        clear_transform_edit();
    }
    interaction_.set_tool(tool);
    if (!stroke_preview_.isNull()) {
        stroke_preview_ = {};
        stroke_before_ = {};
    }
    if (polygon_was_active && !interaction_.polygon_active()) {
        stroke_before_ = {};
        if (polygon_active_changed) {
            polygon_active_changed(false);
        }
    }
    update_tool_cursor();
    update();
}

void MaskCanvas::update_tool_cursor() {
    const AnnotationTool tool = interaction_.tool();
    if (pan_.active()) {
        setCursor(Qt::ClosedHandCursor);
    } else if (tool == AnnotationTool::Brush || tool == AnnotationTool::Eraser) {
        setCursor(!image_.isNull() && editing_enabled_ ? Qt::BlankCursor : Qt::ArrowCursor);
    } else {
        setCursor(tool == AnnotationTool::Pan ? Qt::OpenHandCursor :
                  tool == AnnotationTool::TransformSelection ? Qt::ArrowCursor :
                  tool == AnnotationTool::Pick ? Qt::PointingHandCursor : Qt::CrossCursor);
    }
}

QRectF MaskCanvas::brush_cursor_rect() const {
    const AnnotationTool tool = interaction_.tool();
    if (!brush_cursor_position_ || image_.isNull() || !editing_enabled_ || pan_.active() ||
        (tool != AnnotationTool::Brush && tool != AnnotationTool::Eraser)) {
        return {};
    }
    const QPointF center = QPointF(annotation_point(*brush_cursor_position_)) + QPointF(0.5, 0.5);
    const double radius = interaction_.brush_size() / 2.0;
    const QPointF extent(radius, radius);
    return QRectF(widget_position(center - extent), widget_position(center + extent));
}

int MaskCanvas::zoom_percent() const {
    return qRound(viewport_.zoom() * 100.0);
}

void MaskCanvas::zoom_by(double factor) {
    if (image_.isNull()) return;
    const QSize viewport_size = ImageViewportTransform::fit_viewport(size()).size();
    const QPointF center(viewport_size.width() / 2.0, viewport_size.height() / 2.0);
    if (viewport_.zoom_at(center, factor, image_.size(), viewport_size)) {
        update();
        if (zoom_changed) zoom_changed(zoom_percent());
    }
}

void MaskCanvas::reset_view() {
    viewport_.reset();
    update();
    if (zoom_changed) zoom_changed(zoom_percent());
}

void MaskCanvas::wheelEvent(QWheelEvent* event) {
    if (image_.isNull()) return;

    const QRect viewport = ImageViewportTransform::fit_viewport(size());
    const double factor = event->angleDelta().y() > 0 ? 1.15 : 1.0 / 1.15;
    if (viewport_.zoom_at(event->position() - viewport.topLeft(), factor,
                          image_.size(), viewport.size())) {
        update();
        if (zoom_changed) zoom_changed(zoom_percent());
    }
    event->accept();
}

void MaskCanvas::paintEvent(QPaintEvent*) {
    QPainter painter(this);
    painter.fillRect(rect(), QColor("#18292D"));
    const QRectF target = image_target();
    if (target.isEmpty()) {
        painter.setPen(QColor("#B8C8C6")); painter.drawText(rect(), Qt::AlignCenter, tr("Select an image")); return;
    }
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    painter.drawImage(target, image_);
    if (heatmap_visible_ && !heatmap_overlay_.isNull()) {
        painter.setOpacity(overlay_opacity_);
        painter.drawImage(target, heatmap_overlay_);
    }
    if (prediction_visible_ && !prediction_overlay_.isNull()) {
        painter.setOpacity(std::max(0.10, overlay_opacity_ - 0.03));
        painter.drawImage(target, prediction_overlay_);
    }
    if (overlay_visible_) {
        painter.setOpacity(overlay_opacity_);
        painter.drawImage(target, overlay_);
    }
    if (!stroke_preview_.isNull()) {
        painter.setOpacity(1.0);
        painter.drawImage(target, stroke_preview_);
    }
    if (mask_visible_ && !mask_overlay_.isNull()) {
        painter.setOpacity(std::min(1.0, overlay_opacity_ + 0.25));
        painter.drawImage(target, mask_overlay_);
    }
    painter.setOpacity(1.0);

    auto map_point = [target, this](const QPoint& point) {
        return QPointF(target.left() + (point.x() + 0.5) * target.width() / image_.width(),
                       target.top() + (point.y() + 0.5) * target.height() / image_.height());
    };
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setPen(QPen(QColor("#F4C66A"), 2, Qt::DashLine));
    painter.setBrush(QColor(244, 198, 106, 45));
    if ((interaction_.tool() == AnnotationTool::Rectangle ||
         interaction_.tool() == AnnotationTool::Ellipse ||
         interaction_.tool() == AnnotationTool::ThresholdRoi ||
         interaction_.tool() == AnnotationTool::GrabCutRoi) &&
        interaction_.painting() && interaction_.shape_started() &&
        interaction_.has_hover_point()) {
        const QRectF shape(
            QRectF(map_point(interaction_.shape_start()),
                   map_point(interaction_.hover_point())).normalized());
        if (interaction_.tool() == AnnotationTool::Ellipse) {
            painter.drawEllipse(shape);
        } else {
            painter.drawRect(shape);
        }
    }
    if (interaction_.tool() == AnnotationTool::Polygon && interaction_.polygon_active()) {
        QPolygonF preview;
        for (const QPoint& point : interaction_.polygon_points()) {
            preview << map_point(point);
        }
        if (interaction_.has_hover_point()) {
            preview << map_point(interaction_.hover_point());
        }
        painter.setBrush(Qt::NoBrush);
        painter.drawPolyline(preview);
        for (const QPoint& point : interaction_.polygon_points()) {
            painter.drawEllipse(map_point(point), 3.5, 3.5);
        }
    }
    if (transform_region_) {
        paint_transform_controls(painter);
    }
    const QRectF brush = brush_cursor_rect();
    if (!brush.isEmpty()) {
        QColor color = class_value_ > 0 ? class_colors_.value(class_value_, class_color(class_value_))
                                       : kStrokePreviewColor;
        color.setAlphaF(overlay_opacity_);
        painter.setPen(Qt::NoPen);
        painter.setBrush(color);
        painter.drawEllipse(brush);
        painter.setBrush(Qt::NoBrush);
        const Qt::PenStyle style = interaction_.tool() == AnnotationTool::Eraser ? Qt::DashLine : Qt::SolidLine;
        painter.setPen(QPen(QColor(0, 0, 0, 210), 2, style));
        painter.drawEllipse(brush);
        painter.setPen(QPen(QColor(255, 255, 255, 230), 1, style));
        painter.drawEllipse(brush);
    }
}

void MaskCanvas::mousePressEvent(QMouseEvent* event) {
    if (image_.isNull()) {
        return;
    }
    setFocus(Qt::MouseFocusReason);
    brush_cursor_position_ = event->pos();
    const AnnotationTool tool = interaction_.tool();

    if (event->button() == Qt::LeftButton && tool == AnnotationTool::TransformSelection) {
        if (!overlay_visible_) {
            event->accept();
            return;
        }
        if (transform_region_) {
            const TransformHandle handle = transform_handle_at(event->pos());
            if (handle != TransformHandle::None) {
                begin_transform_drag(handle, image_position(event->pos()));
                event->accept();
                return;
            }
            clear_transform_edit();
            event->accept();
        }
        return;
    }
    if (event->button() == Qt::MiddleButton ||
        (event->button() == Qt::LeftButton && tool == AnnotationTool::Pan)) {
        const QRectF previous = brush_cursor_rect();
        pan_.begin(event->pos());
        update_tool_cursor();
        if (!previous.isEmpty()) {
            update(previous.adjusted(-3, -3, 3, 3).toAlignedRect());
        }
        return;
    }
    if (event->button() == Qt::RightButton && tool == AnnotationTool::Polygon) {
        finish_polygon();
        event->accept();
        return;
    }
    if (event->button() != Qt::LeftButton) {
        return;
    }

    const QPoint image_pixel = image_point(event->pos());
    if (tool == AnnotationTool::Pick) {
        if (image_pixel.x() < 0) {
            return;
        }
        const AnnotationGesture gesture = interaction_.press(image_pixel);
        if (gesture.kind != AnnotationGesture::Kind::Point) {
            return;
        }
        const int value = mask_.constScanLine(gesture.point.y())[gesture.point.x()];
        if (class_picked) {
            class_picked(value);
        }
        return;
    }
    if (!editing_enabled_) {
        return;
    }
    if (tool == AnnotationTool::Fill) {
        if (image_pixel.x() < 0) {
            return;
        }
        const AnnotationGesture gesture = interaction_.press(image_pixel);
        if (gesture.kind == AnnotationGesture::Kind::Point) {
            fill_at(gesture.point);
        }
        return;
    }
    const QPoint point = annotation_point(event->pos());
    const bool polygon_starting = tool == AnnotationTool::Polygon &&
        !interaction_.polygon_active();
    if (tool == AnnotationTool::Brush || tool == AnnotationTool::Eraser) {
        stroke_before_ = mask_;
    }
    const AnnotationGesture gesture = interaction_.press(point);
    if (tool == AnnotationTool::Polygon) {
        update();
        if (polygon_starting && polygon_active_changed) {
            polygon_active_changed(true);
        }
    } else if (gesture.kind == AnnotationGesture::Kind::StrokeStart) {
        if (tool == AnnotationTool::Brush && class_value_ <= 0) {
            stroke_preview_ = QImage(mask_.size(), QImage::Format_ARGB32_Premultiplied);
            stroke_preview_.fill(Qt::transparent);
        }
        paint_at(gesture.point);
    }
}

void MaskCanvas::mouseMoveEvent(QMouseEvent* event) {
    const QRectF previous_brush = brush_cursor_rect();
    brush_cursor_position_ = event->pos();
    const QRectF current_brush = brush_cursor_rect();
    if (previous_brush != current_brush) {
        if (!previous_brush.isEmpty()) {
            update(previous_brush.adjusted(-3, -3, 3, 3).toAlignedRect());
        }
        if (!current_brush.isEmpty()) {
            update(current_brush.adjusted(-3, -3, 3, 3).toAlignedRect());
        }
    }
    if (pan_.active()) {
        viewport_.pan_by(pan_.move(event->pos()));
        update();
        return;
    }
    const AnnotationTool tool = interaction_.tool();
    const bool extended_annotation_tool =
        tool == AnnotationTool::Brush || tool == AnnotationTool::Eraser ||
        tool == AnnotationTool::Polygon || tool == AnnotationTool::Rectangle ||
        tool == AnnotationTool::Ellipse || tool == AnnotationTool::ThresholdRoi ||
        tool == AnnotationTool::GrabCutRoi;
    const QPoint hover = extended_annotation_tool
        ? annotation_point(event->pos()) : image_point(event->pos());
    const AnnotationGesture gesture = interaction_.move(hover);
    if (transform_.dragging()) {
        update_transform_drag(image_position(event->pos()));
        return;
    }
    if (tool == AnnotationTool::TransformSelection && transform_region_) {
        switch (transform_handle_at(event->pos())) {
        case TransformHandle::TopLeft:
        case TransformHandle::BottomRight:
            setCursor(Qt::SizeFDiagCursor);
            break;
        case TransformHandle::TopRight:
        case TransformHandle::BottomLeft:
            setCursor(Qt::SizeBDiagCursor);
            break;
        case TransformHandle::Left:
        case TransformHandle::Right:
            setCursor(Qt::SizeHorCursor);
            break;
        case TransformHandle::Top:
        case TransformHandle::Bottom:
            setCursor(Qt::SizeVerCursor);
            break;
        case TransformHandle::Rotate:
            setCursor(Qt::CrossCursor);
            break;
        case TransformHandle::Body:
            setCursor(Qt::SizeAllCursor);
            break;
        case TransformHandle::None:
            setCursor(Qt::ArrowCursor);
            break;
        }
        return;
    }
    if (gesture.kind == AnnotationGesture::Kind::StrokeSegment) {
        paint_segment(gesture.from, gesture.point);
    } else if (tool == AnnotationTool::Rectangle || tool == AnnotationTool::Ellipse ||
               tool == AnnotationTool::ThresholdRoi || tool == AnnotationTool::GrabCutRoi ||
               tool == AnnotationTool::Polygon) {
        update();
    }
}

void MaskCanvas::leaveEvent(QEvent* event) {
    const QRectF previous = brush_cursor_rect();
    brush_cursor_position_.reset();
    if (!previous.isEmpty()) {
        update(previous.adjusted(-3, -3, 3, 3).toAlignedRect());
    }
    QWidget::leaveEvent(event);
}

void MaskCanvas::mouseReleaseEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton && transform_.dragging()) {
        finish_transform_drag();
        return;
    }
    const AnnotationTool tool = interaction_.tool();
    if (event->button() == Qt::MiddleButton ||
        (event->button() == Qt::LeftButton && tool == AnnotationTool::Pan)) {
        pan_.end();
        if (rect().contains(event->pos())) {
            brush_cursor_position_ = event->pos();
        } else {
            brush_cursor_position_.reset();
        }
        update_tool_cursor();
        const QRectF brush = brush_cursor_rect();
        if (!brush.isEmpty()) {
            update(brush.adjusted(-3, -3, 3, 3).toAlignedRect());
        }
        return;
    }
    if (event->button() != Qt::LeftButton) {
        return;
    }
    const AnnotationGesture gesture = interaction_.release();
    if (gesture.kind == AnnotationGesture::Kind::None) {
        return;
    }
    QImage before = std::exchange(stroke_before_, {});
    if (gesture.kind == AnnotationGesture::Kind::GrabCutRoi) {
        const QRect roi = gesture.rect.intersected(image_.rect());
        update();
        if (!roi.isEmpty() && grabcut_roi_selected) {
            grabcut_roi_selected(roi, image_);
        }
        return;
    }
    if (gesture.kind == AnnotationGesture::Kind::ThresholdRoi) {
        const QRect roi = gesture.rect.intersected(image_.rect());
        update();
        if (!roi.isEmpty() && threshold_roi_selected) {
            threshold_roi_selected(roi, image_.copy(roi));
        }
        return;
    }
    if (gesture.kind == AnnotationGesture::Kind::Ellipse) {
        apply_ellipse(gesture.rect);
        update();
        return;
    }
    if (gesture.kind == AnnotationGesture::Kind::Rectangle) {
        update();
        const QRect rect = gesture.rect.intersected(mask_.rect());
        if (rect.isEmpty()) {
            return;
        }
        const int value = resolve_class();
        if (value <= 0) {
            return;
        }
        before = mask_;
        QPainter painter(&mask_);
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(value, value, value));
        painter.drawRect(rect);
    } else if (!stroke_preview_.isNull()) {
        const QImage preview = std::exchange(stroke_preview_, {});
        update();
        bool has_pixels = false;
        for (int y = 0; y < preview.height() && !has_pixels; ++y) {
            const auto* row = reinterpret_cast<const QRgb*>(preview.constScanLine(y));
            has_pixels = std::any_of(row, row + preview.width(), [](QRgb pixel) { return qAlpha(pixel) > 0; });
        }
        if (!has_pixels) {
            return;
        }
        const int value = resolve_class();
        if (value <= 0) {
            return;
        }
        for (int y = 0; y < mask_.height(); ++y) {
            const auto* source = reinterpret_cast<const QRgb*>(preview.constScanLine(y));
            uchar* target = mask_.scanLine(y);
            for (int x = 0; x < mask_.width(); ++x) {
                if (qAlpha(source[x]) > 0) {
                    target[x] = static_cast<uchar>(value);
                }
            }
        }
    }
    finish_edit(before);
}

void MaskCanvas::mouseDoubleClickEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton && !overlay_visible_ && prediction_visible_ &&
        (interaction_.tool() == AnnotationTool::TransformSelection ||
         interaction_.tool() == AnnotationTool::Pan)) {
        if (result_popup_) {
            result_popup_->close();
        }
        const QPoint point = image_point(event->pos());
        if (point.x() >= 0) {
            const int index = result_item_at(result_items_, image_position(event->pos()));
            if (index >= 0) {
                result_popup_ = show_result_properties(this, event->globalPos(), result_items_[index]);
            }
        }
        event->accept();
        return;
    }
    if (event->button() == Qt::LeftButton && interaction_.tool() == AnnotationTool::Polygon) {
        finish_polygon();
        event->accept();
        return;
    }
    if (event->button() == Qt::LeftButton &&
        interaction_.tool() == AnnotationTool::TransformSelection && overlay_visible_ &&
        editing_enabled_) {
        const QPoint point = image_point(event->pos());
        if (point.x() >= 0 && begin_transform_edit(point)) {
            event->accept();
            return;
        }
    }
    QWidget::mouseDoubleClickEvent(event);
}

void MaskCanvas::keyPressEvent(QKeyEvent* event) {
    if (event->key() == Qt::Key_Escape && !stroke_preview_.isNull()) {
        interaction_.reset();
        stroke_preview_ = {};
        stroke_before_ = {};
        update();
        event->accept();
        return;
    }
    if (event->key() == Qt::Key_Escape && transform_region_) {
        clear_transform_edit();
        event->accept();
        return;
    }
    if (interaction_.tool() == AnnotationTool::Polygon &&
        (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter)) {
        if (interaction_.polygon_points().size() >= 3) {
            finish_polygon();
        }
        event->accept();
        return;
    }
    if (interaction_.tool() == AnnotationTool::Polygon && event->key() == Qt::Key_Escape) {
        cancel_polygon();
        event->accept();
        return;
    }
    QWidget::keyPressEvent(event);
}

int MaskCanvas::resolve_class() const {
    if (!editing_enabled_) {
        return 0;
    }
    return class_value_ > 0 ? class_value_ : (choose_class ? choose_class() : 0);
}

void MaskCanvas::paint_at(const QPoint& point) {
    if (mask_.isNull()) {
        return;
    }
    QPainter painter(stroke_preview_.isNull() ? &mask_ : &stroke_preview_);
    painter.setRenderHint(QPainter::Antialiasing, false);
    painter.setPen(Qt::NoPen);
    const int value = interaction_.tool() == AnnotationTool::Eraser ? 0 : class_value_;
    painter.setBrush(stroke_preview_.isNull() ? QColor(value, value, value) : kStrokePreviewColor);
    painter.drawEllipse(point, interaction_.brush_size() / 2, interaction_.brush_size() / 2);
    painter.end();
    if (stroke_preview_.isNull()) {
        rebuild_overlay();
    }
    update();
}

void MaskCanvas::paint_segment(const QPoint& from, const QPoint& to) {
    if (mask_.isNull()) {
        return;
    }
    const int value = interaction_.tool() == AnnotationTool::Eraser ? 0 : class_value_;
    QPainter painter(stroke_preview_.isNull() ? &mask_ : &stroke_preview_);
    painter.setRenderHint(QPainter::Antialiasing, false);
    const QColor color = stroke_preview_.isNull() ? QColor(value, value, value) : kStrokePreviewColor;
    painter.setPen(QPen(color, interaction_.brush_size(),
                        Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    painter.drawLine(from, to);
    painter.end();
    if (stroke_preview_.isNull()) {
        rebuild_overlay();
    }
    update();
}

void MaskCanvas::fill_at(const QPoint& point) {
    if (mask_.isNull() || !mask_.rect().contains(point)) {
        return;
    }
    const int value = resolve_class();
    if (value <= 0) {
        return;
    }
    const QImage before = mask_;
    const uchar source = mask_.constScanLine(point.y())[point.x()];
    const uchar target = static_cast<uchar>(value);
    if (source == target) {
        return;
    }
    QList<QPoint> pending{point};
    mask_.scanLine(point.y())[point.x()] = target;
    while (!pending.isEmpty()) {
        const QPoint current = pending.takeLast();
        const QPoint neighbours[] = {{current.x() - 1, current.y()}, {current.x() + 1, current.y()},
                                     {current.x(), current.y() - 1}, {current.x(), current.y() + 1}};
        for (const QPoint& next : neighbours) {
            if (next.x() < 0 || next.y() < 0 || next.x() >= mask_.width() || next.y() >= mask_.height()) {
                continue;
            }
            uchar& value = mask_.scanLine(next.y())[next.x()];
            if (value != source) {
                continue;
            }
            value = target;
            pending.append(next);
        }
    }
    finish_edit(before);
}

bool MaskCanvas::begin_transform_edit(const QPoint& point) {
    if (mask_.isNull() || !mask_.rect().contains(point)) {
        return false;
    }
    const int label = mask_.constScanLine(point.y())[point.x()];
    if (label <= 0) {
        return false;
    }

    std::optional<LabelRegionSelection> selection = AnnotationRegionEditService::select_connected_region(
        mask_, point, label);
    if (!selection) {
        return false;
    }
    transform_region_ = std::move(selection);
    transform_base_mask_ = mask_;
    transform_drag_before_ = {};
    transform_.reset();
    setCursor(Qt::SizeAllCursor);
    update();
    return true;
}

void MaskCanvas::clear_transform_edit() {
    const bool was_active = transform_region_.has_value() || transform_.dragging();
    if (transform_.dragging() && !transform_drag_before_.isNull()) {
        mask_ = transform_drag_before_;
        rebuild_overlay();
    }
    transform_region_.reset();
    transform_base_mask_ = {};
    transform_drag_before_ = {};
    transform_.reset();
    if (interaction_.tool() == AnnotationTool::TransformSelection) {
        setCursor(Qt::ArrowCursor);
    }
    if (was_active) {
        update();
    }
}

QPolygonF MaskCanvas::transform_frame() const {
    if (!transform_region_) {
        return {};
    }
    const QRectF bounds = AnnotationRegionEditService::region_bounds(*transform_region_);
    if (bounds.isEmpty()) {
        return {};
    }
    return transform_.frame(bounds);
}

void MaskCanvas::paint_transform_controls(QPainter& painter) const {
    const QPolygonF frame = transform_frame();
    if (frame.size() != 4) {
        return;
    }
    QPolygonF widget_frame;
    for (const QPointF& point : frame) {
        widget_frame << widget_position(point);
    }
    SelectionTransformInteraction::paint_controls(painter, widget_frame);
}

MaskCanvas::TransformHandle MaskCanvas::transform_handle_at(
    const QPointF& widget_point) const {
    const QPolygonF frame = transform_frame();
    if (frame.size() != 4) {
        return TransformHandle::None;
    }
    QPolygonF widget_frame;
    for (const QPointF& point : frame) {
        widget_frame << widget_position(point);
    }
    return SelectionTransformInteraction::handle_at(
        widget_point, widget_frame,
        transform_region_contains(image_position(widget_point)));
}

bool MaskCanvas::transform_region_contains(const QPointF& image_point) const {
    if (!transform_region_) {
        return false;
    }
    bool invertible = false;
    const QTransform inverse = transform_.matrix().inverted(&invertible);
    if (!invertible) {
        return false;
    }
    const QPointF source_point = inverse.map(image_point);
    const int x = static_cast<int>(std::floor(source_point.x()));
    const int y = static_cast<int>(std::floor(source_point.y()));
    return transform_region_->region.contains(y, x);
}

void MaskCanvas::begin_transform_drag(TransformHandle handle, const QPointF& point) {
    if (!transform_region_ || transform_base_mask_.isNull()) {
        return;
    }
    transform_drag_before_ = mask_;
    transform_.begin_drag(handle, point);
}

void MaskCanvas::update_transform_drag(const QPointF& point) {
    if (!transform_region_ || transform_base_mask_.isNull()) {
        return;
    }
    const QRectF bounds = AnnotationRegionEditService::region_bounds(*transform_region_);
    if (!transform_.update_drag(bounds, point)) {
        return;
    }
    mask_ = AnnotationRegionEditService::transformed_mask(
        transform_base_mask_, *transform_region_, transform_.matrix());
    rebuild_overlay();
    update();
}

void MaskCanvas::finish_transform_drag() {
    if (!transform_.dragging()) {
        return;
    }
    transform_.end_drag();
    const QImage before = transform_drag_before_;
    transform_drag_before_ = {};
    finish_edit(before);
}

void MaskCanvas::finish_edit(const QImage& before) {
    if (before.isNull() || mask_ == before) {
        update();
        return;
    }
    undo_stack_->push(new MaskCommand(this, before, mask_));
}

void MaskCanvas::finish_polygon() {
    const AnnotationGesture gesture = interaction_.finish_polygon();
    if (gesture.kind != AnnotationGesture::Kind::Polygon) {
        update();
        return;
    }
    update();
    if (polygon_active_changed) {
        polygon_active_changed(false);
    }
    if (!gesture.polygon.boundingRect().intersects(mask_.rect())) {
        return;
    }
    const int value = resolve_class();
    if (value <= 0) {
        return;
    }
    const QImage before = mask_;
    QPainter painter(&mask_);
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(value, value, value));
    painter.drawPolygon(gesture.polygon);
    painter.end();
    finish_edit(before);
}

void MaskCanvas::cancel_polygon() {
    const bool active = interaction_.polygon_active();
    interaction_.cancel_polygon();
    stroke_before_ = {};
    update();
    if (active && polygon_active_changed) {
        polygon_active_changed(false);
    }
}

void MaskCanvas::rebuild_overlay() {
    if (mask_.isNull()) { overlay_ = {}; return; }
    overlay_ = QImage(mask_.size(), QImage::Format_ARGB32_Premultiplied);
    overlay_.fill(Qt::transparent);
    for (int y = 0; y < mask_.height(); ++y) {
        const uchar* source = mask_.constScanLine(y);
        QRgb* destination = reinterpret_cast<QRgb*>(overlay_.scanLine(y));
        for (int x = 0; x < mask_.width(); ++x) {
            const int value = source[x];
            destination[x] = hidden_class_values_.contains(value) ? 0 :
                class_colors_.value(value, class_color(value)).rgba();
        }
    }
}

} // namespace studio
