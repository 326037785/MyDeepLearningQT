#include "modules/task/ui/training/training_input_editor.h"
#include "modules/task/ui/training/training_controls.h"
#include "modules/task/application/training/training_fields.h"

#include <QCheckBox>
#include <QComboBox>
#include <QGridLayout>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QVBoxLayout>

namespace studio {

using training_ui::field_label;
using training_ui::compact_control;

TrainingInputEditor::TrainingInputEditor(QGridLayout* run_grid) : QObject(run_grid) {
    QWidget* run_section = run_grid->parentWidget();
    auto* image_size = new QWidget(run_section);
    image_size_ = image_size;
    image_size_->setObjectName("trainingImageSizeRow");
    auto* image_size_layout = new QHBoxLayout(image_size);
    image_size_layout->setContentsMargins(0, 0, 0, 0);
    image_size_layout->setSpacing(ThemeTokens::Space1);
    image_width_ = new QSpinBox(image_size);
    image_height_ = new QSpinBox(image_size);
    image_width_->setObjectName("trainingImageWidth");
    image_height_->setObjectName("trainingImageHeight");
    for (auto* value : {image_width_, image_height_}) {
        value->setRange(1, 8192);
        value->setSingleStep(1);
        value->setButtonSymbols(QAbstractSpinBox::NoButtons);
        compact_control(value);
    }
    image_size_separator_ = new QLabel("×", image_size);
    image_size_separator_->setProperty("configFieldLabel", true);
    image_size_separator_->setAlignment(Qt::AlignCenter);
    image_size_layout->addWidget(image_width_);
    image_size_layout->addWidget(image_size_separator_);
    image_size_layout->addWidget(image_height_);
    image_size_preset_ = new QComboBox(image_size);
    image_size_preset_->setObjectName("trainingImageSizePreset");
    image_size_preset_->setAccessibleName(tr("Square training image size"));
    for (const int side : detection_input_sizes) {
        image_size_preset_->addItem(QStringLiteral("%1 × %1").arg(side), side);
    }
    compact_control(image_size_preset_);
    image_size_layout->addWidget(image_size_preset_);
    image_size_preset_->hide();
    // Patch mode replaces the whole-image size in the same cells with two
    // height/width rows; each mode keeps its own values.
    const auto size_row = [](QWidget* parent,
            const QString& height_name, const QString& width_name, QSpinBox*& height, QSpinBox*& width) {
        auto* row = new QWidget(parent);
        auto* layout = new QHBoxLayout(row);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(ThemeTokens::Space1);
        height = new QSpinBox(row);
        height->setObjectName(height_name);
        width = new QSpinBox(row);
        width->setObjectName(width_name);
        for (auto* value : {height, width}) {
            value->setButtonSymbols(QAbstractSpinBox::NoButtons);
            compact_control(value);
        }
        layout->addWidget(field_label(tr("H"), row));
        layout->addWidget(height, 1);
        layout->addWidget(field_label(tr("W"), row));
        layout->addWidget(width, 1);
        row->hide();
        return row;
    };
    auto* size_labels = new QWidget(run_section);
    auto* size_labels_layout = new QVBoxLayout(size_labels);
    size_labels_layout->setContentsMargins(0, 0, 0, 0);
    size_labels_layout->setSpacing(ThemeTokens::Space1);
    size_label_ = field_label(tr("Input size"), size_labels);
    patch_size_label_ = field_label(tr("Patch size"), size_labels);
    step_size_label_ = field_label(tr("Training stride"), size_labels);
    patch_size_label_->hide();
    step_size_label_->hide();
    size_labels_layout->addWidget(size_label_);
    size_labels_layout->addWidget(patch_size_label_);
    size_labels_layout->addWidget(step_size_label_);
    auto* size_values = new QWidget(run_section);
    auto* size_values_layout = new QVBoxLayout(size_values);
    size_values_layout->setContentsMargins(0, 0, 0, 0);
    size_values_layout->setSpacing(ThemeTokens::Space1);
    patch_size_row_ = size_row(size_values, "trainingPatchHeight", "trainingPatchWidth",
                               patch_height_, patch_width_);
    patch_size_row_->setObjectName("trainingPatchSizeRow");
    step_size_row_ = size_row(size_values, "trainingStepHeight", "trainingStepWidth",
                              step_height_, step_width_);
    step_size_row_->setObjectName("trainingStepSizeRow");
    for (QSpinBox* value : {patch_height_, patch_width_}) {
        value->setRange(1, 8192);
        value->setSingleStep(1);
    }
    for (auto* value : {step_height_, step_width_}) {
        value->setRange(1, 8192);
    }
    patch_height_->setToolTip(tr("Patch height in pixels."));
    patch_width_->setToolTip(tr("Patch width in pixels."));
    step_height_->setToolTip(tr("Training stride height in pixels; greater than 0 and not above the patch height."));
    step_width_->setToolTip(tr("Training stride width in pixels; greater than 0 and not above the patch width."));
    patch_height_->setAccessibleName(tr("Patch height"));
    patch_width_->setAccessibleName(tr("Patch width"));
    step_height_->setAccessibleName(tr("Training stride height"));
    step_width_->setAccessibleName(tr("Training stride width"));
    size_values_layout->addWidget(image_size);
    size_values_layout->addWidget(patch_size_row_);
    size_values_layout->addWidget(step_size_row_);
    by_patch_ = new QCheckBox(tr("Patch training"), size_values);
    by_patch_->setObjectName("trainingByPatch");
    by_patch_->setToolTip(tr("Train on fixed-size windows of the original resolution instead of whole images."));
    by_patch_->hide();
    size_values_layout->addWidget(by_patch_);
    run_grid->addWidget(size_labels, 0, 0, Qt::AlignTop);
    run_grid->addWidget(size_values, 1, 0, Qt::AlignTop);
    for (QSpinBox* value : {image_width_, image_height_, patch_height_, patch_width_, step_height_, step_width_}) {
        connect(value, qOverload<int>(&QSpinBox::valueChanged), this, [this] { changed(); });
    }
    connect(by_patch_, &QCheckBox::toggled, this, [this](bool patch) {
        show_patch(patch);
        changed();
    });
    connect(image_size_preset_, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int index) {
        if (index < 0) {
            return;
        }
        const int side = image_size_preset_->itemData(index).toInt();
        const QSignalBlocker block_width(image_width_);
        const QSignalBlocker block_height(image_height_);
        image_width_->setValue(side);
        image_height_->setValue(side);
        changed();
    });
}

void TrainingInputEditor::show_patch(bool patch) {
    size_label_->setVisible(!patch);
    image_size_->setVisible(!patch);
    patch_size_label_->setVisible(patch);
    patch_size_row_->setVisible(patch);
    step_size_label_->setVisible(patch);
    step_size_row_->setVisible(patch);
}

void TrainingInputEditor::load(const TaskNodeConfig& task) {
    const QSignalBlocker preset(image_size_preset_);
    image_width_->setValue(task.training.image_width);
    image_height_->setValue(task.training.image_height);
    by_patch_->setChecked(training_fields(task).count(TrainingField::PatchSize) && task.training.by_patch);
    patch_height_->setValue(task.training.patch_size[0]);
    patch_width_->setValue(task.training.patch_size[1]);
    step_height_->setValue(task.training.step_size[0]);
    step_width_->setValue(task.training.step_size[1]);
    const auto& fields = training_fields(task);
    image_width_->setVisible(fields.count(TrainingField::ImageSize));
    image_height_->setVisible(fields.count(TrainingField::ImageSize));
    image_size_separator_->setVisible(fields.count(TrainingField::ImageSize));
    image_size_preset_->setVisible(fields.count(TrainingField::SquareSize));
    by_patch_->setVisible(fields.count(TrainingField::PatchSize));
    show_patch(by_patch_->isChecked());
    image_size_preset_->setCurrentIndex(image_size_preset_->findData(
        task.training.image_width == task.training.image_height ? task.training.image_width : 0));
}

void TrainingInputEditor::commit(TaskNodeConfig& task) const {
    auto& value = task.training;
    const auto& fields = training_fields(task);
    using F = TrainingField;
    if (fields.count(F::ImageSize) || fields.count(F::SquareSize)) {
        value.image_width = image_width_->value();
        value.image_height = image_height_->value();
    }
    if (fields.count(F::PatchSize)) {
        value.by_patch = by_patch_->isChecked();
        value.patch_size = {patch_height_->value(), patch_width_->value()};
    }
    if (fields.count(F::StepSize)) {
        value.step_size = {step_height_->value(), step_width_->value()};
    }
}

void TrainingInputEditor::set_locked(bool locked) {
    image_size_->setEnabled(!locked);
    by_patch_->setEnabled(!locked);
    patch_size_row_->setEnabled(!locked);
    step_size_row_->setEnabled(!locked);
}

} // namespace studio
