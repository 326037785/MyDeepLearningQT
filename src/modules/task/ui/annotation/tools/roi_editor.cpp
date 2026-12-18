#include "roi_editor.h"
#include "roi_canvas.h"
#include "common/ui/icon_provider.h"
#include "annotation_tool_group_button.h"
#include "modules/task/application/task_dataset_binding.h"

#include "modules/task/application/annotation/roi_batch_apply.h"
#include "modules/task/ui/samples/sample_browser.h"
#include <QCheckBox>
#include <QDoubleSpinBox>
#include <QFrame>
#include <QButtonGroup>
#include <QComboBox>
#include <QHBoxLayout>
#include <QImageReader>
#include <QMessageBox>
#include <QPushButton>
#include <QSignalBlocker>
#include <QToolButton>
#include <algorithm>

namespace studio {

RoiEditor::RoiEditor(QWidget* canvas, std::function<QRectF()> target,
                     QHBoxLayout* tools, QHBoxLayout* layers, QButtonGroup* group)
    : QObject(canvas), overlay_(new RoiCanvas(canvas, std::move(target))) {
    auto* shapes = new AnnotationToolGroupButton(tools->parentWidget(), "roi", tr("ROI"));
    shapes->setObjectName("taskEditRoi");
    shapes->add_tool("roiRectangleAction", tr("Rectangle"), tr("ROI"), IconProvider::icon("roi"));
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
    auto_match_->setToolTip(tr("Automatically locate the current ROI in target images"));
    all_->setToolTip(tr("Apply ROI to all samples in the current list"));
    forward_->setToolTip(tr("Apply ROI to all following samples in the current list"));
    for (QWidget* widget : std::initializer_list<QWidget*>{apply_, cancel_, separator_, auto_match_, all_, max_error_, forward_, specific_}) {
        layers->insertWidget(position++, widget);
    }
    overlay_->confirm = [this] {
        if (tool->isChecked()) { apply_->click(); }
    };
    overlay_->changed = [this] { refresh_actions(); };
    connect(tool, &QToolButton::toggled, this, [this](bool selected) {
        if (!selected) { inputs_->setCurrentIndex(0); }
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
        tool->setChecked(true);
        return true;
    };
    overlay_->delete_selected = [this] { remove(); };
    connect(cancel_, &QPushButton::clicked, this, &RoiEditor::finish_edit);
    connect(apply_, &QPushButton::clicked, this, [this] {
        TaskSampleBinding* sample = current();
        if (!sample) { return; }
        sample->image_rois.resize(sample->image_paths.size());
        sample->image_rois[index_] = overlay_->effective();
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
    const bool valid = sample && !size_.isEmpty();
    tool->setEnabled(valid);
    const bool editing = valid && tool->isChecked();
    overlay_->reset(index_ ? alternate_.size() : size_, valid ? sample->image_roi(index_) : QRect(),
                    editing, alternate_);
    overlay_->setVisible(valid);
    overlay_->raise();
    if (editing) { overlay_->setFocus(Qt::OtherFocusReason); }
    inputs_->setVisible(editing && inputs_->count() > 1);
    separator_->setVisible(editing);
    auto_match_->setVisible(editing);
    for (QPushButton* button : {apply_, cancel_, all_, forward_}) {
        button->setVisible(editing);
    }
    refresh_actions();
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
    if (!sample || !tool->isChecked() || overlay_->draft().isEmpty()) { return; }
    const bool saved = sample->image_roi(index_).isValid();
    if (saved) { sample->image_rois[index_] = {}; }
    finish_edit();
    if (saved && committed) { committed(); }
}

void RoiEditor::set_browser(SampleBrowser* browser) {
    browser_ = browser;
}

void RoiEditor::refresh_actions() {
    const bool valid = overlay_->effective().isValid();
    apply_->setEnabled(valid);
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
    const bool specific = scope == RoiApplyScope::Specific;
    if (specific && (!auto_match_->isChecked() || !specific_->isEnabled())) { return; }
    const int skipped = apply_roi_batch(*data, {id_, index_, overlay_->draft(), overlay_->effective(),
        scope, auto_match_->isChecked(), browser_->visible_sample_ids(), max_error_->value()});
    if (skipped < 0) {
        QMessageBox::warning(overlay_, tr("Cannot apply ROI"), tr("The source image is unavailable."));
        return;
    }
    finish_edit();
    if (committed) { committed(); }
    if (skipped > 0) {
        QMessageBox::warning(overlay_, tr("Apply ROI"), tr("Skipped %1 image(s).").arg(skipped));
    }
}

} // namespace studio
