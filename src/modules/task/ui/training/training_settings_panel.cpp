#include "modules/task/ui/training/training_input_editor.h"
#include "modules/task/ui/training/training_controls.h"
#include "modules/task/ui/training/training_settings_panel.h"
#include "modules/task/application/training/training_fields.h"
#include "common/ui/icon_provider.h"
#include "common/ui/ui_metrics.h"
#include "modules/task/application/catalog/model_spec_catalog.h"
#include "modules/task/application/task_workspace_service.h"
#include "modules/task/ui/models/model_presentation.h"
#include "modules/task/ui/pages/augmentation_dialog.h"

#include <QAbstractSpinBox>
#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QGridLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>

namespace studio {

using training_ui::field_label;
using training_ui::compact_control;

namespace {

class CompactDoubleSpinBox final : public QDoubleSpinBox {
public:
    explicit CompactDoubleSpinBox(QWidget* parent = nullptr)
        : QDoubleSpinBox(parent) {}

protected:
    QString textFromValue(double value) const override {
        QString text = QString::number(value, 'f', decimals());
        while (text.contains('.') && text.endsWith('0')) text.chop(1);
        if (text.endsWith('.')) { text.chop(1); }
        return text;
    }
};

QFrame* divider(QWidget* parent) {
    auto* line = new QFrame(parent);
    line->setFrameShape(QFrame::HLine);
    line->setProperty("sectionDivider", true);
    return line;
}

QWidget* path_editor(QWidget* parent,
                     QLineEdit*& edit,
                     const QString& object_name,
                     const QString& button_name,
                     std::function<QString()> choose,
                     std::function<void(const QString&)> commit) {
    auto* row = new QWidget(parent);
    row->setMinimumWidth(0);
    auto* layout = new QHBoxLayout(row);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(ThemeTokens::Space1);
    edit = new QLineEdit(row);
    edit->setObjectName(object_name);
    edit->setMinimumWidth(0);
    edit->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    auto* browse = new QToolButton(row);
    browse->setObjectName(button_name);
    IconProvider::configure(browse, "folder", QObject::tr("Browse"));
    layout->addWidget(edit, 1);
    layout->addWidget(browse);
    QObject::connect(edit, &QLineEdit::editingFinished, row,
                     [edit, commit] { commit(edit->text().trimmed()); });
    QObject::connect(browse, &QToolButton::clicked, row, [edit, choose, commit] {
        const QString selected = choose();
        if (selected.isEmpty()) { return; }
        edit->setText(selected);
        commit(selected);
    });
    return row;
}

} // namespace

TrainingSettingsPanel::TrainingSettingsPanel(QWidget* parent) : QFrame(parent) {
    QFrame* inspector = this;
    inspector->setObjectName("trainingSettingsContainer");
    QVBoxLayout* inspector_layout = new QVBoxLayout(inspector);
    inspector_layout->setContentsMargins(8, 8, 8, 8);
    QFrame* settings_card = new QFrame(inspector);
    settings_card->setObjectName("trainingSettingsCard");
    QVBoxLayout* settings_card_layout = new QVBoxLayout(settings_card);
    settings_card_layout->setContentsMargins(8, 6, 8, 6);
    inspector_layout->addWidget(settings_card, 1);
    workspace_scroll_ = new QScrollArea(settings_card);
    workspace_scroll_->viewport()->setObjectName("trainingSettingsViewport");
    settings_card_layout->addWidget(workspace_scroll_, 1);
    workspace_scroll_->setObjectName("trainingSettingsScrollArea");
    workspace_scroll_->setWidgetResizable(true);
    workspace_scroll_->setFrameShape(QFrame::NoFrame);
    workspace_scroll_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    workspace_scroll_->setMinimumWidth(220);
    auto* settings = new QWidget;
    settings_panel_ = settings;
    settings->setObjectName("trainingSettingsPanel");
    settings->setMinimumWidth(220);
    workspace_scroll_->setWidget(settings);
    auto* settings_layout = new QVBoxLayout(settings);
    settings_layout->setContentsMargins(0, 0, ThemeTokens::Space2, 0);
    settings_layout->setSpacing(8);

    auto* configuration_heading = new QLabel(tr("Training setup"), settings);
    configuration_heading->setProperty("sectionTitle", true);
    settings_layout->addWidget(configuration_heading);

    auto* model_section = new QFrame(settings);
    model_section->setObjectName("trainingModelConfigSection");
    model_section->setFrameShape(QFrame::NoFrame);
    auto* model_grid = new QGridLayout(model_section);
    model_grid->setContentsMargins(ThemeTokens::Space2, ThemeTokens::Space1,
                                   ThemeTokens::Space2, ThemeTokens::Space1);
    model_grid->setHorizontalSpacing(ThemeTokens::Space2);
    model_grid->setVerticalSpacing(ThemeTokens::Space1);
    model_scale_ = new QComboBox(settings);
    model_scale_->setObjectName("modelScaleCombo");
    model_index_ = new QComboBox(settings);
    model_index_->setObjectName("modelIndexCombo");
    compact_control(model_scale_);
    compact_control(model_index_);
    model_grid->addWidget(field_label(tr("Capacity"), model_section), 0, 0);
    model_grid->addWidget(field_label(tr("Network"), model_section), 0, 1);
    model_grid->addWidget(model_scale_, 1, 0);
    model_grid->addWidget(model_index_, 1, 1);
    model_grid->setColumnStretch(0, 1);
    model_grid->setColumnStretch(1, 1);
    settings_layout->addWidget(model_section);
    settings_layout->addWidget(divider(settings));

    auto* run_section = new QFrame(settings);
    run_section->setObjectName("trainingRunConfigSection");
    run_section->setFrameShape(QFrame::NoFrame);
    auto* run_grid = new QGridLayout(run_section);
    run_grid->setContentsMargins(ThemeTokens::Space2, ThemeTokens::Space1,
                                 ThemeTokens::Space2, ThemeTokens::Space1);
    run_grid->setHorizontalSpacing(ThemeTokens::Space2);
    run_grid->setVerticalSpacing(6);
    input_ = new TrainingInputEditor(run_grid);
    batch_size_ = new QSpinBox(run_section);
    batch_size_->setObjectName("trainingBatchSize");
    batch_size_->setRange(1, 1024);
    batch_size_->setButtonSymbols(QAbstractSpinBox::NoButtons);
    compact_control(batch_size_);
    epochs_ = new QSpinBox(run_section);
    epochs_->setObjectName("trainingEpochs");
    epochs_->setRange(1, 100000);
    epochs_->setButtonSymbols(QAbstractSpinBox::NoButtons);
    compact_control(epochs_);
    learning_rate_ = new CompactDoubleSpinBox(run_section);
    learning_rate_->setObjectName("trainingLearningRate");
    learning_rate_->setDecimals(8);
    learning_rate_->setRange(0.00000001, 1.0);
    learning_rate_->setSingleStep(0.0001);
    learning_rate_->setButtonSymbols(QAbstractSpinBox::NoButtons);
    compact_control(learning_rate_);
    use_gpu_ = new QCheckBox(tr("GPU"), run_section);
    use_gpu_->setObjectName("trainingUseGpu");
    use_gpu_->setToolTip(tr("Prefer GPU when an available training device supports it."));
    compact_control(use_gpu_);
    run_grid->addWidget(field_label(tr("Device"), run_section), 0, 1);
    run_grid->addWidget(use_gpu_, 1, 1);
    run_grid->addWidget(field_label(tr("Batch"), run_section), 2, 0);
    run_grid->addWidget(field_label(tr("Epochs"), run_section), 2, 1);
    run_grid->addWidget(batch_size_, 3, 0);
    run_grid->addWidget(epochs_, 3, 1);
    run_grid->addWidget(field_label(tr("Learning rate"), run_section), 4, 0);
    run_grid->addWidget(learning_rate_, 5, 0, 1, 2);
    run_grid->setColumnStretch(0, 1);
    run_grid->setColumnStretch(1, 1);
    run_grid->addWidget(field_label(tr("Data augmentation"), run_section), 6, 0, 1, 2);
    augmentation_button_ = new QPushButton(tr("Off"), run_section);
    augmentation_button_->setObjectName("trainingAugmentationButton");
    compact_control(augmentation_button_);
    run_grid->addWidget(augmentation_button_, 7, 0, 1, 2);
    settings_layout->addWidget(run_section);

    advanced_toggle_ = new QPushButton(settings);
    advanced_toggle_->setObjectName("trainingAdvancedToggle");
    advanced_toggle_->setCheckable(true);
    advanced_toggle_->setProperty("disclosureRow", true);
    compact_control(advanced_toggle_);
    advanced_toggle_->setToolTip(
        tr("Show optimizer, scheduler, worker, and regularization settings."));
    settings_layout->addWidget(advanced_toggle_);
    advanced_panel_ = new QFrame(settings);
    advanced_panel_->setObjectName("trainingAdvancedPanel");
    advanced_panel_->setFrameShape(QFrame::NoFrame);
    advanced_panel_->hide();
    auto* advanced_form = new QFormLayout(advanced_panel_);
    advanced_form->setContentsMargins(ThemeTokens::Space2, ThemeTokens::Space1,
                                      ThemeTokens::Space2, ThemeTokens::Space1);
    advanced_form->setHorizontalSpacing(ThemeTokens::Space2);
    advanced_form->setVerticalSpacing(ThemeTokens::Space1);
    advanced_form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    advanced_form->setLabelAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    save_interval_ = new QSpinBox(advanced_panel_);
    save_interval_->setObjectName("trainingSaveInterval");
    save_interval_->setRange(1, 100000);
    save_interval_->setButtonSymbols(QAbstractSpinBox::NoButtons);
    save_interval_->setToolTip(tr("Save weights after this many epochs. Stopping before the first checkpoint discards the new run."));
    compact_control(save_interval_);
    advanced_form->addRow(tr("Save every (epochs)"), save_interval_);

    workers_ = new QSpinBox(advanced_panel_);
    workers_->setRange(0, 64);
    workers_->setButtonSymbols(QAbstractSpinBox::NoButtons);
    compact_control(workers_);
    weight_decay_ = new CompactDoubleSpinBox(advanced_panel_);
    weight_decay_->setDecimals(8);
    weight_decay_->setRange(0, 1);
    weight_decay_->setButtonSymbols(QAbstractSpinBox::NoButtons);
    compact_control(weight_decay_);
    optimizer_ = new QComboBox(advanced_panel_);
    optimizer_->addItems({"adam", "sgd", "adamw", "adaptive"});
    compact_control(optimizer_);
    scheduler_ = new QComboBox(advanced_panel_);
    scheduler_->addItems({"cosine", "step", "adaptive"});
    scheduler_->addItem(tr("Smooth Trapezoidal"), "smooth_trapezoidal");
    compact_control(scheduler_);
    advanced_form->addRow(tr("Workers"), workers_);
    advanced_form->addRow(tr("Weight decay"), weight_decay_);
    advanced_form->addRow(tr("Optimizer"), optimizer_);
    advanced_form->addRow(tr("Scheduler"), scheduler_);
    QLineEdit* output = nullptr;
    auto* output_row = path_editor(
        advanced_panel_, output, "trainingOutputDirectory", "trainingOutputBrowseButton",
        [this] {
            return QFileDialog::getExistingDirectory(
                this, tr("Training output directory"), output_directory_->text());
        },
        [this](const QString& value) {
            if (!service_ || rebuilding_) { return; }
            service_->task().training.output_directory = value.toStdString();
            if (changed) { changed(); }
        });
    output_directory_ = output;
    compact_control(output_directory_);
    advanced_form->addRow(tr("Output directory"), output_row);
    settings_layout->addWidget(advanced_panel_);

    settings_layout->addWidget(divider(settings));
    start_ = new QPushButton(tr("Start training"), settings);
    start_->setObjectName("trainingStartButton");
    start_->setProperty("primary", true);
    settings_layout->addWidget(start_);
    settings_layout->addStretch();

    connect(augmentation_button_, &QPushButton::clicked, this, [this] {
        if (!service_) { return; }
        const auto& samples = service_->task().dataset_binding.samples;
        const QString sample = samples.empty() || samples.front().image_paths.empty()
            ? QString() : QString::fromStdString(samples.front().image_paths.front());
        AugmentationDialog dialog(
            jocelin::config::tool_type_from_string(service_->task().task),
            service_->task().training.augment, this, sample);
        if (dialog.exec() != QDialog::Accepted) { return; }
        service_->task().training.augment = dialog.value();
        update_advanced_presentation();
        if (changed) { changed(); }
    });
    connect(advanced_toggle_, &QPushButton::toggled, this, [this](bool shown) {
        advanced_panel_->setVisible(shown);
        update_advanced_presentation();
        QTimer::singleShot(0, this, [this, shown] {
            update_training_content_height();
            if (shown && workspace_scroll_ && advanced_panel_) {
                workspace_scroll_->ensureWidgetVisible(
                    advanced_panel_, 0, ThemeTokens::Space3);
            }
        });
    });

    connect(model_scale_, qOverload<int>(&QComboBox::currentIndexChanged), this, [this] {
        if (rebuilding_) { return; }
        populate_model_options();
        commit_model_spec();
    });
    connect(model_index_, qOverload<int>(&QComboBox::currentIndexChanged), this,
            [this] { commit_model_spec(); });
    auto commit_settings = [this] {
        update_advanced_presentation();
        if (rebuilding_ || !service_) { return; }
        auto& value = service_->task().training;
        const auto& fields = training_fields(service_->task());
        using F = TrainingField;
        input_->commit(service_->task());
        value.batch_size = batch_size_->value();
        value.save_interval = save_interval_->value();
        if (fields.count(F::Epochs)) {
            value.epochs = epochs_->value();
        }
        if (fields.count(F::LearningRate)) {
            value.learning_rate = static_cast<float>(learning_rate_->value());
        }
        if (fields.count(F::Workers)) {
            value.workers = workers_->value();
        }
        if (fields.count(F::WeightDecay)) {
            value.weight_decay = static_cast<float>(weight_decay_->value());
        }
        if (fields.count(F::Optimizer)) {
            value.optimizer = optimizer_->currentText().toStdString();
        }
        if (fields.count(F::Scheduler)) {
            value.scheduler = scheduler_->currentData().isValid()
                ? scheduler_->currentData().toString().toStdString()
                : scheduler_->currentText().toStdString();
        }
        service_->task().device = use_gpu_->isChecked()
            ? jocelin::config::Device{jocelin::config::DeviceType::Gpu, 0, "cuda:0"}
            : jocelin::config::cpu_device();
        if (changed) { changed(); }
    };
    input_->changed = commit_settings;
    connect(batch_size_, qOverload<int>(&QSpinBox::valueChanged), this, [commit_settings](int) { commit_settings(); });
    connect(epochs_, qOverload<int>(&QSpinBox::valueChanged), this, [commit_settings](int) { commit_settings(); });
    connect(save_interval_, qOverload<int>(&QSpinBox::valueChanged), this, [commit_settings](int) { commit_settings(); });
    connect(learning_rate_, qOverload<double>(&QDoubleSpinBox::valueChanged), this, [commit_settings](double) { commit_settings(); });
    connect(workers_, qOverload<int>(&QSpinBox::valueChanged), this, [commit_settings](int) { commit_settings(); });
    connect(weight_decay_, qOverload<double>(&QDoubleSpinBox::valueChanged), this, [commit_settings](double) { commit_settings(); });
    connect(optimizer_, qOverload<int>(&QComboBox::currentIndexChanged), this, [commit_settings](int) { commit_settings(); });
    connect(scheduler_, qOverload<int>(&QComboBox::currentIndexChanged), this, [commit_settings](int) { commit_settings(); });
    connect(use_gpu_, &QCheckBox::toggled, this, [commit_settings](bool) { commit_settings(); });
    update_advanced_presentation();
    update_training_content_height();
}

void TrainingSettingsPanel::update_advanced_presentation() {
    if (!advanced_toggle_ || !optimizer_ || !scheduler_ || !workers_) { return; }
    if (service_) {
        const auto& augment = service_->task().training.augment;
        const int count = int(jocelin::config::AugmentCatalog::enabled_operator_ids(augment).size());
        augmentation_button_->setText(count ? tr("%1 enabled · %2%    ›").arg(count).arg(qRound(100 * augment.probability))
                                            : tr("Configure augmentation…"));
    }
    auto display_name = [](QString value) {
        if (value.compare("sgd", Qt::CaseInsensitive) == 0) {
            return QStringLiteral("SGD");
        }
        if (value.compare("adamw", Qt::CaseInsensitive) == 0) {
            return QStringLiteral("AdamW");
        }
        if (!value.isEmpty()) {
            value[0] = value[0].toUpper();
        }
        return value;
    };
    const QString optimizer = display_name(optimizer_->currentText());
    const QString scheduler = display_name(scheduler_->currentText());
    advanced_toggle_->setText(
        tr("Advanced    %1 · %2 · %3 workers    %4")
            .arg(optimizer)
            .arg(scheduler)
            .arg(workers_->value())
            .arg(advanced_toggle_->isChecked()
                     ? QStringLiteral("⌄")
                     : QStringLiteral("›")));
    advanced_toggle_->setAccessibleName(
        tr("Advanced training settings: %1, %2, %3 workers")
            .arg(optimizer)
            .arg(scheduler)
            .arg(workers_->value()));
}

void TrainingSettingsPanel::update_training_content_height() {
    if (!settings_panel_ || !settings_panel_->layout()) { return; }
    settings_panel_->layout()->activate();
}

void TrainingSettingsPanel::populate_model_options() {
    if (!service_) { return; }
    const int current = service_->task().model_index;
    const QString capacity = model_scale_->currentData().toString();
    const QSignalBlocker block(model_index_);
    model_index_->clear();
    for (const auto& option : model_spec_options) {
        if (service_->task().task != option.task || capacity != option.scale ||
            model_index_->findData(option.index) >= 0) { continue; }
        model_index_->addItem(tr("Model %1").arg(option.index), option.index);
    }
    int index = model_index_->findData(current);
    if (index < 0 && model_index_->count() > 0) { index = 0; }
    model_index_->setCurrentIndex(index);
    model_index_->setEnabled(model_index_->count() > 1);
}

void TrainingSettingsPanel::commit_model_spec() {
    if (rebuilding_ || !service_) { return; }
    if (model_scale_->currentIndex() >= 0) {
        service_->task().model_scale = model_scale_->currentData().toString().toStdString();
    }
    if (model_index_->currentIndex() >= 0) {
        service_->task().model_index = model_index_->currentData().toInt();
    }
    const QSignalBlocker block(epochs_);
    epochs_->setValue(training_epochs(service_->task()));
    set_locked(locked_);
    if (changed) {
        changed();
    }
}

void TrainingSettingsPanel::refresh(TaskWorkspaceService* service) {
    service_ = service;
    if (!service_) {
        return;
    }
    rebuilding_ = true;
    const auto& task = service_->task();
    model_scale_->clear();
    for (const auto& option : model_spec_options) {
        if (task.task != option.task || model_scale_->findData(option.scale) >= 0) { continue; }
        model_scale_->addItem(model_scale_label(option.scale, task.task), option.scale);
    }
    model_scale_->setCurrentIndex(
        std::max(0, model_scale_->findData(QString::fromStdString(task.model_scale))));
    populate_model_options();
    model_index_->setCurrentIndex(
        std::max(0, model_index_->findData(task.model_index)));
    input_->load(task);
    batch_size_->setValue(task.training.batch_size);
    epochs_->setValue(training_epochs(task));
    save_interval_->setValue(task.training.save_interval);
    learning_rate_->setValue(task.training.learning_rate);
    workers_->setValue(task.training.workers);
    weight_decay_->setValue(task.training.weight_decay);
    optimizer_->setCurrentText(QString::fromStdString(task.training.optimizer));
    const QString schedulerName = QString::fromStdString(task.training.scheduler);
    const int schedulerIndex = scheduler_->findData(schedulerName);
    if (schedulerIndex >= 0) {
        scheduler_->setCurrentIndex(schedulerIndex);
    } else {
        scheduler_->setCurrentText(schedulerName);
    }
    use_gpu_->setChecked(task.device.type == jocelin::config::DeviceType::Gpu);
    output_directory_->setText(QString::fromStdString(task.training.output_directory));
    rebuilding_ = false;
    update_advanced_presentation();
    set_locked(locked_);
    QTimer::singleShot(0, this, [this] { update_training_content_height(); });
}

void TrainingSettingsPanel::set_locked(bool locked) {
    locked_ = locked;
    if (!service_) {
        return;
    }
    const auto& fields = training_fields(service_->task());
    using F = TrainingField;
    model_index_->setEnabled(!locked && model_index_->count() > 1);
    model_scale_->setEnabled(!locked);
    batch_size_->setEnabled(!locked);
    use_gpu_->setEnabled(!locked);
    input_->set_locked(locked);
    epochs_->setEnabled(!locked && fields.count(F::Epochs));
    learning_rate_->setEnabled(!locked && fields.count(F::LearningRate));
    augmentation_button_->setEnabled(!locked && fields.count(F::Augment));
    advanced_panel_->setEnabled(!locked && (fields.count(F::Optimizer) || fields.count(F::Scheduler) ||
                                            fields.count(F::WeightDecay) || fields.count(F::Workers)));
    optimizer_->setEnabled(fields.count(F::Optimizer));
    scheduler_->setEnabled(fields.count(F::Scheduler));
    workers_->setEnabled(fields.count(F::Workers));
    weight_decay_->setEnabled(fields.count(F::WeightDecay));
}

} // namespace studio
