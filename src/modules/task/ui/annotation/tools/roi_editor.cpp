#include "roi_editor.h"
#include "roi_canvas.h"
#include "common/ui/icon_provider.h"
#include "annotation_tool_group_button.h"
#include "modules/task/application/task_dataset_binding.h"

#include "modules/task/application/annotation/roi_batch_apply.h"
#include "modules/task/ui/samples/sample_browser.h"
#include <common/geometry/annular.h>
#include <common/processor/annular_map.h>
#include <QAction>
#include <QCheckBox>
#include <QColor>
#include <QFutureWatcher>
#include <QtConcurrentRun>
#include <QDoubleSpinBox>
#include <QFrame>
#include <QButtonGroup>
#include <QComboBox>
#include <QHBoxLayout>
#include <QImageReader>
#include <QLabel>
#include <QMessageBox>
#include <QPainter>
#include <QPointer>
#include <QPushButton>
#include <QSignalBlocker>
#include <QToolButton>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>
#include <exception>

namespace studio {

struct StripResult {
    QImage image;
    QString error;
};

static StripResult unwrap_preview(QImage source, QImage overlay, double opacity,
                                  jocelin::geo::Annulus ring) {
    try {
        using jocelin::processor::AnnularMap;
        const jocelin::geo::AnnularTransform transform(ring);
        const AnnularMap map(transform, cv::Size(source.width(), source.height()),
                             AnnularMap::Direction::Unwrap);
        const QImage rgb = source.convertToFormat(QImage::Format_RGB888);
        const cv::Mat input(rgb.height(), rgb.width(), CV_8UC3,
                            const_cast<uchar*>(rgb.constBits()), rgb.bytesPerLine());
        const cv::Mat strip = map.image(input);
        QImage image(strip.data, strip.cols, strip.rows, static_cast<int>(strip.step),
                     QImage::Format_RGB888);
        if (!overlay.isNull() && overlay.size() == source.size()) {
            // MaskCanvas supplies the visible class colors as premultiplied ARGB.
            const cv::Mat colors(overlay.height(), overlay.width(), CV_8UC4,
                                 const_cast<uchar*>(overlay.constBits()), overlay.bytesPerLine());
            const cv::Mat labels = map.mask(colors);
            const QImage layer(labels.data, labels.cols, labels.rows, static_cast<int>(labels.step),
                               QImage::Format_ARGB32_Premultiplied);
            QPainter painter(&image);
            painter.setOpacity(opacity);
            painter.drawImage(0, 0, layer);
        }
        return {image.copy(), {}};
    } catch (const std::exception& error) {
        return {{}, QString::fromUtf8(error.what())};
    }
}

class AnnularPreview final : public QWidget {
public:
    explicit AnnularPreview(QWidget* parent) : QWidget(parent) {
        setFixedHeight(128);
        setProperty("imagePreview", true);
        hide();
        connect(&worker_, &QFutureWatcher<StripResult>::finished, this, [this] {
            busy_ = false;
            if (running_epoch_ == epoch_) {
                result_ = worker_.result();
                update();
            }
            if (pending_) { start(); }
        });
    }

    std::function<QImage()> source;
    std::function<QImage()> overlay;
    std::function<double()> opacity;

    void reset() {
        ++epoch_;
        pending_ = false;
        result_ = {};
        source_ = {};
        overlay_ = {};
        hide();
    }

    void request(jocelin::geo::Annulus ring, const QImage& alternate) {
        show();
        if (!ring.valid()) {
            ++epoch_;
            pending_ = false;
            result_ = {{}, tr("Drag on the image to draw an annulus.")};
            update();
            return;
        }
        ring_ = ring;
        source_ = alternate.isNull() ? source() : alternate;
        overlay_ = alternate.isNull() ? overlay() : QImage{};
        opacity_ = opacity();
        pending_ = true;
        if (!busy_) { start(); }
    }

private:
    void start() {
        pending_ = false;
        busy_ = true;
        running_epoch_ = epoch_;
        // Only implicitly shared image snapshots cross the thread boundary.
        worker_.setFuture(QtConcurrent::run(unwrap_preview, source_, overlay_, opacity_, ring_));
    }

    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        painter.fillRect(rect(), QColor("#18292D"));
        painter.setPen(Qt::white);
        if (result_.image.isNull()) {
            painter.drawText(rect(), Qt::AlignCenter | Qt::TextWordWrap,
                             result_.error.isEmpty() ? tr("Preparing preview…") : result_.error);
            return;
        }
        const QSize scaled = result_.image.size().scaled(size(), Qt::KeepAspectRatio);
        QRect target(QPoint(), scaled);
        target.moveCenter(rect().center());
        painter.drawImage(target, result_.image);
    }

    QFutureWatcher<StripResult> worker_;
    StripResult result_;
    QImage source_;
    QImage overlay_;
    double opacity_ = 0.0;
    jocelin::geo::Annulus ring_{};
    int epoch_ = 0;
    int running_epoch_ = 0;
    bool pending_ = false;
    bool busy_ = false;
};

RoiEditor::RoiEditor(QWidget* canvas, std::function<QRectF()> target,
                     QHBoxLayout* tools, QHBoxLayout* layers, QButtonGroup* group,
                     bool annular_supported)
    : QObject(canvas), overlay_(new RoiCanvas(canvas, std::move(target))) {
    auto* shapes = new AnnotationToolGroupButton(tools->parentWidget(), "roi", tr("ROI"));
    shapes->setObjectName("taskEditRoi");
    const auto change_shape = [this] {
        if (overlay_->is_annular() != annular_selected()) { reload(); }
    };
    rectangle_action_ = shapes->add_tool("roiRectangleAction", tr("Rectangle"), tr("ROI"),
                     IconProvider::icon("roi"), change_shape);
    if (annular_supported) {
        annular_action_ = shapes->add_tool("roiAnnularAction", tr("Annular"), tr("ROI"),
                                           IconProvider::icon("annulus"), change_shape);
    }
    tool = shapes;
    tool->setEnabled(false);
    if (group) {
        tools->insertWidget(tools->indexOf(group->buttons().last()) + 1, tool);
        group->addButton(tool);
    } else {
        tools->addWidget(tool);
    }
    int position = layers->count();
    for (int i = 0; i < layers->count(); ++i) {
        if (layers->itemAt(i)->spacerItem()) { position = i; break; }
    }
    inputs_ = new QComboBox(layers->parentWidget());
    layers->insertWidget(position++, inputs_);
    apply_ = new QPushButton(tr("Apply"));
    cancel_ = new QPushButton(tr("Cancel"));
    preview_ = new QPushButton(tr("Preview"));
    preview_->setCheckable(true);
    preview_->setChecked(true);
    QFrame* line = new QFrame;
    line->setFrameShape(QFrame::VLine);
    separator_ = line;
    auto_match_ = new QCheckBox(tr("Auto Match"));
    all_ = new QPushButton(tr("All"));
    forward_ = new QPushButton(tr("Forward"));
    max_error_ = new QDoubleSpinBox;
    max_error_->setPrefix(tr("Max Error "));
    max_error_->setRange(0.0, 1.0);
    max_error_->setDecimals(2);
    max_error_->setSingleStep(0.01);
    max_error_->setValue(RoiBatchRequest{}.max_error);
    max_error_->setToolTip(tr("Forward and Specific accept matches at or below this error. "
                              "Lower values are stricter. All ignores this limit."));
    specific_ = new QPushButton(tr("Specific"));
    specific_->setToolTip(tr("Apply ROI only to matching images in the current list"));
    apply_->setToolTip(tr("Apply ROI to the current image (Enter)"));
    cancel_->setToolTip(tr("Discard ROI changes"));
    preview_->setToolTip(tr("Preview the unwrapped annular ROI"));
    auto_match_->setToolTip(tr("Automatically locate the current ROI in target images"));
    all_->setToolTip(tr("Apply ROI to all samples in the current list"));
    forward_->setToolTip(tr("Apply ROI to all following samples in the current list"));
    for (QWidget* widget : std::initializer_list<QWidget*>{apply_, cancel_, preview_, separator_, auto_match_, all_, max_error_, forward_, specific_}) {
        layers->insertWidget(position++, widget);
    }
    overlay_->confirm = [this] {
        if (tool->isChecked()) { apply_->click(); }
    };
    overlay_->changed = [this] {
        refresh_actions();
        if (overlay_->is_annular()) { refresh_preview(); }
    };
    connect(tool, &QToolButton::toggled, this, [this](bool selected) {
        if (!selected && index_ != 0) { inputs_->setCurrentIndex(0); return; }
        reload();
    });
    connect(inputs_, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int index) {
        index_ = std::max(0, index);
        alternate_ = {};
        TaskSampleBinding* sample = current();
        if (index_ && sample) {
            QImageReader reader(QString::fromStdString(sample->image_paths.at(index_)));
            reader.setAutoTransform(true);
            alternate_ = reader.read();
            if (alternate_.isNull()) {
                inputs_->setCurrentIndex(0);
                return;
            }
        }
        reload();
    });
    overlay_->select_border = [this] {
        if (tool->group() && !tool->group()->buttons().first()->isChecked()) {
            return false;
        }
        QAction* shape = overlay_->is_annular() ? annular_action_ : rectangle_action_;
        if (shape && !shape->isChecked()) {
            shape->trigger();
        } else {
            tool->setChecked(true);
        }
        return true;
    };
    overlay_->delete_selected = [this] { remove(); };
    connect(cancel_, &QPushButton::clicked, this, &RoiEditor::finish_edit);
    connect(preview_, &QPushButton::clicked, this, &RoiEditor::refresh_preview);
    connect(apply_, &QPushButton::clicked, this, [this] {
        TaskSampleBinding* sample = current();
        if (!sample) { return; }
        if (overlay_->is_annular()) {
            const jocelin::geo::Annulus annulus = overlay_->effective_annulus();
            if (!annulus.valid()) { return; }
            sample->image_annuli.resize(sample->image_paths.size());
            sample->image_annuli[index_] = annulus;
            sample->image_rois.resize(sample->image_paths.size());
            sample->image_rois[index_] = {};
        } else {
            sample->image_rois.resize(sample->image_paths.size());
            sample->image_rois[index_] = overlay_->effective();
            sample->image_annuli.resize(sample->image_paths.size());
            sample->image_annuli[index_] = {};
        }
        finish_edit();
        if (committed) { committed(); }
    });
    connect(all_, &QPushButton::clicked, this, [this] { apply_batch(RoiApplyScope::All); });
    connect(auto_match_, &QCheckBox::toggled, this, &RoiEditor::refresh_actions);
    connect(specific_, &QPushButton::clicked, this, [this] { apply_batch(RoiApplyScope::Specific); });
    connect(forward_, &QPushButton::clicked, this, [this] { apply_batch(RoiApplyScope::Forward); });
    reload();
}

TaskSampleBinding* RoiEditor::current() const {
    TaskDatasetBinding* data = binding ? binding() : nullptr;
    if (!data || id_.empty()) { return nullptr; }
    for (TaskSampleBinding& sample : data->samples) {
        if (sample.sample_id == id_ && index_ < static_cast<int>(sample.image_paths.size())) {
            return &sample;
        }
    }
    return nullptr;
}

bool RoiEditor::annular_selected() const {
    return annular_action_ && annular_action_->isChecked();
}

void RoiEditor::set_sample(const std::string& id, QSize size) {
    id_ = id;
    size_ = size;
    index_ = 0;
    alternate_ = {};
    const QSignalBlocker blocker(inputs_);
    inputs_->clear();
    const TaskSampleBinding* sample = current();
    if (sample) {
        for (const std::string& path : sample->image_paths) {
            inputs_->addItem(tr("Image %1").arg(inputs_->count() + 1), QString::fromStdString(path));
        }
    }
    reload();
}

void RoiEditor::reload() {
    const TaskSampleBinding* sample = current();
    const QSize current_size = index_ ? alternate_.size() : size_;
    const bool valid = sample && !current_size.isEmpty();
    const bool editing = valid && tool->isChecked();
    const bool annular_editing = editing && annular_selected();
    const jocelin::geo::Annulus saved_annulus = sample
        ? sample->image_annulus(index_) : jocelin::geo::Annulus{};
    const bool has_annulus = annular_action_ && valid
        && saved_annulus.fits(current_size.width(), current_size.height());
    if (annular_editing || (!editing && has_annulus)) {
        overlay_->reset_annulus(current_size,
            has_annulus ? saved_annulus : jocelin::geo::Annulus{},
            editing, alternate_);
    } else {
        overlay_->reset(current_size, valid ? sample->image_roi(index_) : QRect(),
                        editing, alternate_);
    }
    tool->setEnabled(valid);
    overlay_->setVisible(valid);
    overlay_->raise();
    if (editing) { overlay_->setFocus(Qt::OtherFocusReason); }
    inputs_->setVisible(editing && inputs_->count() > 1);
    separator_->setVisible(editing);
    auto_match_->setVisible(editing && !annular_editing);
    preview_->setVisible(annular_editing);
    for (QPushButton* button : {apply_, cancel_, all_, forward_}) {
        button->setVisible(editing);
    }
    refresh_actions();
    if (strip_) { strip_->reset(); }
    if (annular_editing) { refresh_preview(); }
}

void RoiEditor::finish_edit() {
    if (tool->group()) {
        tool->group()->buttons().first()->click();
    } else {
        tool->setChecked(false);
    }
}

void RoiEditor::remove() {
    TaskSampleBinding* sample = current();
    if (!sample || !tool->isChecked()) { return; }
    const bool saved_annulus = sample->image_annulus(index_).valid();
    const bool saved_rect = sample->image_roi(index_).isValid();
    const bool has_draft = overlay_->is_annular()
        ? overlay_->draft_annulus().valid() : !overlay_->draft().isEmpty();
    if (!has_draft && !saved_annulus && !saved_rect) { return; }
    if (saved_annulus) {
        sample->image_annuli.resize(sample->image_paths.size());
        sample->image_annuli[index_] = {};
    }
    if (saved_rect) {
        sample->image_rois[index_] = {};
    }
    finish_edit();
    if (saved_annulus || saved_rect) {
        if (committed) { committed(); }
    }
}

void RoiEditor::set_browser(SampleBrowser* browser) {
    browser_ = browser;
}

void RoiEditor::refresh_actions() {
    const bool valid = overlay_->is_annular()
        ? overlay_->effective_annulus().valid()
        : overlay_->effective().isValid();
    apply_->setEnabled(valid);
    preview_->setEnabled(overlay_->is_annular());
    const int row = browser_ ? browser_->currentRow() : -1;
    const bool active = valid && row >= 0 && !browser_->isRowHidden(row) &&
        browser_->item(row)->data(Qt::UserRole).toString().toStdString() == id_;
    all_->setEnabled(active);
    const bool show_specific = !auto_match_->isHidden() && auto_match_->isChecked();
    max_error_->setVisible(show_specific);
    specific_->setVisible(show_specific);
    specific_->setEnabled(show_specific && active);
    int next = row + 1;
    while (active && next < browser_->count() && browser_->isRowHidden(next)) { ++next; }
    forward_->setEnabled(active && next < browser_->count());
}

void RoiEditor::apply_batch(RoiApplyScope scope) {
    TaskDatasetBinding* data = binding ? binding() : nullptr;
    if (!data || !browser_) { return; }
    const bool annular = overlay_->is_annular();
    const bool specific = scope == RoiApplyScope::Specific;
    if (specific && (annular || !auto_match_->isChecked() || !specific_->isEnabled())) { return; }
    const bool auto_match = !annular && auto_match_->isChecked();
    RoiBatchRequest request{id_, index_, overlay_->draft(), overlay_->effective(),
        scope, auto_match, browser_->visible_sample_ids(), max_error_->value()};
    if (annular) {
        request.shape = RoiShape::Annulus;
        request.annulus = overlay_->effective_annulus();
        if (!request.annulus.valid()) { return; }
    }
    const int skipped = apply_roi_batch(*data, request);
    if (skipped < 0) {
        QMessageBox::warning(overlay_, tr("Cannot apply ROI"), tr("The source image is unavailable."));
        return;
    }
    finish_edit();
    QPointer<RoiEditor> editor(this);
    if (committed) { committed(); }
    if (editor && skipped > 0) {
        QMessageBox::warning(overlay_, tr("Apply ROI"), tr("Skipped %1 image(s).").arg(skipped));
    }
}

void RoiEditor::install_preview(QVBoxLayout* layout, std::function<QImage()> source,
                                std::function<QImage()> overlay, std::function<double()> opacity) {
    strip_ = new AnnularPreview(layout->parentWidget());
    connect(this, &QObject::destroyed, strip_, &AnnularPreview::reset);
    strip_->source = std::move(source);
    strip_->overlay = std::move(overlay);
    strip_->opacity = std::move(opacity);
    layout->addWidget(strip_);
}

void RoiEditor::refresh_preview() {
    if (!strip_) { return; }
    if (!tool->isChecked() || !preview_->isChecked() || preview_->isHidden() || !overlay_->is_annular()) {
        strip_->reset();
        return;
    }
    strip_->request(overlay_->effective_annulus(), alternate_);
}

} // namespace studio
