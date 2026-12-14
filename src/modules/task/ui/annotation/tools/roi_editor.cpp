#include "roi_editor.h"
#include "roi_canvas.h"
#include "common/ui/icon_provider.h"
#include "annotation_tool_group_button.h"
#include "modules/task/application/task_dataset_binding.h"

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
    all_ = new QPushButton(tr("Apply All"));
    cancel_ = new QPushButton(tr("Cancel"));
    for (QPushButton* button : {apply_, all_, cancel_}) {
        layers->insertWidget(position++, button);
    }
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
    connect(all_, &QPushButton::clicked, this, &RoiEditor::apply_all);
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
    for (QPushButton* button : {apply_, all_, cancel_}) {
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

void RoiEditor::refresh_actions() {
    const bool valid = overlay_->effective().isValid();
    apply_->setEnabled(valid);
    all_->setEnabled(valid);
}

void RoiEditor::apply_all() {
    TaskDatasetBinding* data = binding ? binding() : nullptr;
    if (!data || !current()) { return; }
    std::vector<std::vector<QRect>> pending;
    int cleared = 0;
    for (const TaskSampleBinding& sample : data->samples) {
        pending.emplace_back();
        for (const std::string& path : sample.image_paths) {
            const QSize size = roi_image_size(path);
            if (size.isEmpty()) {
                QMessageBox::warning(overlay_, tr("Cannot apply ROI"),
                    tr("Cannot read %1. No images were changed.").arg(QString::fromStdString(path)));
                return;
            }
            const QRect clipped = overlay_->draft().intersected(QRect(QPoint(), size));
            pending.back().push_back(clipped);
            if (clipped.isEmpty()) {
                ++cleared;
            }
        }
    }
    QString message = tr("Overwrite existing ROIs on all images in this task?");
    if (cleared > 0) {
        message += tr("\n%1 image(s) have no overlap. Their ROI will be cleared, restoring full-image processing.").arg(cleared);
    }
    if (QMessageBox::question(overlay_, tr("Apply All"), message,
                              QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) {
        return;
    }
    for (size_t i = 0; i < pending.size(); ++i) {
        data->samples[i].image_rois = std::move(pending[i]);
    }
    finish_edit();
    if (committed) { committed(); }
}

} // namespace studio
