#include "modules/task/ui/pages/dataset_split_view.h"

#include "common/ui/ui_metrics.h"
#include "modules/task/application/task_dataset_binding.h"
#include "modules/task/application/task_workspace_service.h"
#include "modules/task/presentation/sample_presentation.h"
#include "modules/task/ui/samples/sample_browser.h"
#include "modules/task/ui/pages/task_page_ui.h"

#include "common/ui/icon_provider.h"
#include "modules/task/ui/results/image_result_canvas.h"

#include <QToolButton>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QSpinBox>
#include <QSplitter>
#include <QVBoxLayout>

#include <vector>
#include <utility>

namespace studio {

using task_page::metric_card;

DatasetSplitView::DatasetSplitView(QWidget* parent) : QWidget(parent) {
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(ThemeTokens::Space2, ThemeTokens::Space1,
                             ThemeTokens::Space2, ThemeTokens::Space2);
    root->setSpacing(ThemeTokens::Space1);

    auto* metrics = new QGridLayout;
    metrics->setSpacing(ThemeTokens::Space2);
    metrics->addWidget(metric_card(tr("TRAIN"), train_value_, this), 0, 0);
    metrics->addWidget(metric_card(tr("VALIDATION"), validation_value_, this), 0, 1);
    metrics->addWidget(metric_card(tr("TEST"), test_value_, this), 0, 2);
    for (int column = 0; column < 3; ++column) metrics->setColumnStretch(column, 1);
    root->addLayout(metrics);

    auto* generator = new QFrame(this);
    generator->setProperty("sectionPanel", true);
    auto* generator_layout = new QHBoxLayout(generator);
    generator_layout->setContentsMargins(ThemeTokens::Space3, ThemeTokens::Space2,
                                         ThemeTokens::Space3, ThemeTokens::Space2);
    train_percent_ = new QSpinBox(generator);
    train_percent_->setObjectName("splitTrainPercent");
    validation_percent_ = new QSpinBox(generator);
    validation_percent_->setObjectName("splitValidationPercent");
    test_percent_ = new QSpinBox(generator);
    test_percent_->setObjectName("splitTestPercent");
    seed_ = new QSpinBox(generator);
    seed_->setObjectName("splitRandomSeed");
    for (auto* value : {train_percent_, validation_percent_, test_percent_}) {
        value->setRange(0, 100);
        value->setSuffix("%");
    }
    train_percent_->setValue(80);
    validation_percent_->setValue(20);
    test_percent_->setValue(0);
    seed_->setRange(0, 999999999);
    seed_->setValue(42);
    auto* apply = new QPushButton(tr("Apply smart split"), generator);
    apply->setObjectName("applySmartSplitButton");
    apply->setProperty("primary", true);
    auto* reset = new QPushButton(tr("Reset manual overrides"), generator);
    reset->setObjectName("resetSplitOverridesButton");
    reset->setProperty("compact", true);
    generator_layout->addWidget(new QLabel(tr("Train"), generator));
    generator_layout->addWidget(train_percent_);
    generator_layout->addWidget(new QLabel(tr("Validation"), generator));
    generator_layout->addWidget(validation_percent_);
    generator_layout->addWidget(new QLabel(tr("Test"), generator));
    generator_layout->addWidget(test_percent_);
    generator_layout->addWidget(new QLabel(tr("Seed"), generator));
    generator_layout->addWidget(seed_);
    generator_layout->addStretch();
    generator_layout->addWidget(reset);
    generator_layout->addWidget(apply);
    root->addWidget(generator);

    warning_ = new QLabel(this);
    warning_->setObjectName("splitAnnotationWarning");
    warning_->setProperty("inlineWarning", true);
    warning_->setWordWrap(true);
    root->addWidget(warning_);

    auto* content = new QSplitter(Qt::Horizontal, this);
    content->setObjectName("splitContentSplitter");
    auto* thumbnail_panel = new QFrame(content);
    thumbnail_panel->setProperty("sectionPanel", true);
    auto* thumbnail_layout = new QVBoxLayout(thumbnail_panel);
    thumbnail_layout->setContentsMargins(ThemeTokens::Space2, ThemeTokens::Space2,
                                         ThemeTokens::Space2, ThemeTokens::Space2);
    thumbnails_ = new SampleBrowser(thumbnail_panel);
    thumbnails_->setObjectName("splitThumbnailList");
    thumbnails_->setIconSize(QSize(72, 54));
    thumbnail_layout->addWidget(thumbnails_, 1);

    auto* toolbar = new QHBoxLayout;
    auto* count = new QLabel(this);
    count->setProperty("eyebrow", true);
    toolbar->addWidget(count);
    auto* select_all = new QPushButton(tr("Select all"), this);
    select_all->setProperty("compact", true);
    toolbar->addWidget(select_all);
    connect(select_all, &QPushButton::clicked, thumbnails_, &QListWidget::selectAll);
    toolbar->addStretch();
    toolbar->addWidget(thumbnails_->filter());
    auto* settings = new QPushButton(tr("Smart split"), this);
    settings->setCheckable(true);
    settings->setProperty("primary", true);
    toolbar->addWidget(settings);
    connect(settings, &QPushButton::toggled, generator, &QWidget::setVisible);
    generator->hide();
    root->insertLayout(1, toolbar);

    auto* panel = new QFrame(content);
    panel->setProperty("sectionPanel", true);
    auto* preview = new QVBoxLayout(panel);
    preview->setContentsMargins(ThemeTokens::Space2, ThemeTokens::Space2,
                                ThemeTokens::Space2, ThemeTokens::Space2);
    preview->addWidget(new QLabel(tr("Scroll to zoom · Middle-drag to pan"), panel));
    auto* canvas = new ImageResultCanvas(panel);
    preview->addWidget(canvas, 1);
    auto* navigation = new QHBoxLayout;
    auto* info = new QLabel(panel);
    info->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    navigation->addWidget(info, 1);
    auto* previous = new QToolButton(panel);
    auto* next = new QToolButton(panel);
    IconProvider::configure(previous, "previous", tr("Previous sample"), 16);
    IconProvider::configure(next, "next", tr("Next sample"), 16);
    auto* position = new QLabel(panel);
    navigation->addWidget(previous);
    navigation->addWidget(position);
    navigation->addWidget(next);
    preview->addLayout(navigation);
    connect(previous, &QToolButton::clicked, this, [this] { thumbnails_->move_visible(-1); });
    connect(next, &QToolButton::clicked, this, [this] { thumbnails_->move_visible(1); });

    auto* assignment = new QHBoxLayout;
    assignment->addWidget(new QLabel(tr("Current sample"), panel));
    QList<QToolButton*> buttons;
    for (const QString& key : {QStringLiteral("train"), QStringLiteral("validation"),
                               QStringLiteral("test"), QStringLiteral("auto")}) {
        auto* button = new QToolButton(panel);
        button->setProperty("panelCommand", true);
        button->setText(key == "auto" ? tr("Automatic") : split_label(key.toStdString()));
        button->setCheckable(true);
        buttons.append(button);
        assignment->addWidget(button);
        connect(button, &QToolButton::clicked, this, [this, key] {
            const std::string id = thumbnails_->current_sample_id().toStdString();
            if (!service_ || id.empty()) {
                return;
            }
            if (key == "auto") {
                service_->restore_automatic_split(id, thumbnails_->visible_sample_ids());
            } else {
                service_->set_sample_split(id, key.toStdString());
            }
            refresh_assignments();
            if (changed) {
                changed();
            }
        });
    }
    assignment->addStretch();
    preview->addLayout(assignment);
    content->addWidget(thumbnail_panel);
    content->addWidget(panel);
    content->setCollapsible(1, false);
    content->setCollapsible(0, false);
    content->setStretchFactor(0, 0);
    content->setStretchFactor(1, 1);
    content->setSizes({240, 900});
    root->addWidget(content, 1);
    connect(apply, &QPushButton::clicked, this, [this] { apply_smart_split(); });
    connect(reset, &QPushButton::clicked, this, [this] {
        if (!service_) { return; }
        const std::vector<std::string> scope = thumbnails_->visible_sample_ids();
        if (scope.empty()) {
            if (status) { status(tr("No visible samples to reset.")); }
            return;
        }
        const auto settings = service_->binding().split_settings;
        service_->assign_reproducible_split(
            settings.train_percent, settings.validation_percent,
            settings.test_percent, settings.seed, true, scope);
        refresh_assignments();
        if (changed) { changed(); }
        if (status) {
            status(
            tr("Manual split overrides were reset for %1 visible sample(s) and the smart split was recalculated.")
                .arg(static_cast<qulonglong>(scope.size())));
        }
    });
    const auto show_current = [this, canvas, info, previous, next, position, count, buttons, select_all] {
        const int row = thumbnails_->currentRow();
        int visible = 0;
        int index = 0;
        for (int i = 0; i < thumbnails_->count(); ++i) {
            if (!thumbnails_->isRowHidden(i)) {
                ++visible;
                if (i == row) {
                    index = visible;
                }
            }
        }
        count->setText(tr("Samples  %1 / %2").arg(visible).arg(thumbnails_->count()));
        select_all->setEnabled(visible > 0);
        previous->setEnabled(index > 1);
        next->setEnabled(index > 0 && index < visible);
        position->setText(tr("%1 / %2").arg(index).arg(visible));
        const int source = thumbnails_->current_source_index();
        const bool valid = service_ && index > 0 && source >= 0 &&
            source < static_cast<int>(service_->binding().samples.size());
        for (QToolButton* button : buttons) {
            button->setEnabled(valid);
            button->setChecked(false);
        }
        if (!valid) {
            canvas->clear();
            preview_path_.clear();
            info->clear();
            info->setToolTip({});
            return;
        }
        const TaskSampleBinding& sample = service_->binding().samples.at(source);
        const std::string split = normalized_split(sample.split);
        buttons[split == "train" ? 0 : split == "validation" ? 1 : 2]->setChecked(true);
        buttons[3]->setChecked(!sample.split_manual);
        const QString path = sample.image_paths.empty() ? QString{} :
            QString::fromStdString(sample.image_paths.front());
        QString error;
        if (path.isEmpty() || path != preview_path_) {
            canvas->clear();
            preview_path_.clear();
            if (!path.isEmpty() && canvas->load(path, &error)) {
                preview_path_ = path;
            }
        }
        const QString name = image_display_name(source, sample);
        info->setText(error.isEmpty() ? tr("%1 · %2").arg(name, annotation_label(sample)) : error);
        info->setToolTip(thumbnails_->item(row)->toolTip());
    };
    show_current();
    thumbnails_->visibility_changed = show_current;
    thumbnails_->current_requested = [show_current](int, const QString&) {
        show_current();
        return true;
    };
    thumbnails_->split_requested = [this](const std::vector<std::string>& ids,
                                           const std::string& value) {
        if (!service_) { return; }
        for (const auto& id : ids) service_->set_sample_split(id, value);
        refresh_assignments();
        if (changed) { changed(); }
    };
    UiMetrics::apply_semantic_metrics(this);
}

void DatasetSplitView::set_service(TaskWorkspaceService* service) {
    service_ = service;
    thumbnails_->bind_filter(service, filter_state);
    refresh_assignments(false);
}

void DatasetSplitView::refresh() {
    if (service_) {
        service_->refresh_quality();
    }
    refresh_assignments(false);
}

void DatasetSplitView::refresh_assignments(bool split_only) {
    if (!split_only) {
        preview_path_.clear();
    }
    std::vector<SampleBrowserEntry> browser_entries;
    if (!service_) {
        thumbnails_->set_entries(browser_entries);
        thumbnails_->visibility_changed();
        warning_->hide();
        refresh_stats();
        return;
    }
    thumbnails_->filter()->refresh_classes();
    const auto split_settings = service_->binding().split_settings;
    train_percent_->setValue(split_settings.train_percent);
    validation_percent_->setValue(split_settings.validation_percent);
    test_percent_->setValue(split_settings.test_percent);
    seed_->setValue(static_cast<int>(split_settings.seed));
    const auto& samples = service_->binding().samples;
    int malformed = 0;
    for (int sample_index = 0;
         sample_index < static_cast<int>(samples.size());
         ++sample_index) {
        const auto& sample = samples[static_cast<size_t>(sample_index)];
        if (!sample.selected) {
            continue;
        }
        if ((sample.split == "train" || sample.split == "validation") && !sample.quality_issues.empty()) {
            ++malformed;
        }
        const QString display_name = image_display_name(sample_index, sample);
        const QString annotation_text = annotation_label(sample);
        const QString tooltip = sample_image_tooltip(display_name, sample, annotation_text);
        SampleBrowserEntry browser_entry;
        browser_entry.sample_id = sample.sample_id;
        browser_entry.image_path = sample.image_paths.empty()
            ? QString{}
            : QString::fromStdString(sample.image_paths.front());
        browser_entry.display_name = display_name;
        browser_entry.annotation_state = annotation_text;
        browser_entry.split_state = split_label(normalized_split(sample.split));
        browser_entry.tooltip = tooltip;
        browser_entry.source_index = sample_index;
        browser_entries.push_back(std::move(browser_entry));
    }
    thumbnails_->set_entries(browser_entries);
    if (service_->source_node_id() == 0) {
        thumbnails_->visibility_changed();
    }
    warning_->setVisible(malformed > 0);
    warning_->setText(
        tr("%1 sample(s) have quality issues that must be fixed or deselected before training.")
            .arg(malformed));
    refresh_stats();
}

void DatasetSplitView::refresh_stats() {
    const auto stats = service_ ? service_->split_stats() : TaskSplitStats{};
    train_value_->setText(QString::number(stats.train));
    validation_value_->setText(
        stats.derived_validation > 0
            ? tr("%1 (+%2 derived/shared)")
                  .arg(stats.validation)
                  .arg(stats.derived_validation)
            : QString::number(stats.validation));
    validation_value_->setToolTip(
        stats.derived_validation > 0
            ? tr("No validation split was explicitly assigned. %1 training sample(s) will also be evaluated as a deterministic derived validation set.")
                  .arg(stats.shared_validation)
            : tr("Explicit validation assignments"));
    test_value_->setText(QString::number(stats.test));
}

void DatasetSplitView::apply_smart_split() {
    if (!service_) { return; }
    try {
        const std::vector<std::string> scope = thumbnails_->visible_sample_ids();
        if (scope.empty()) {
            if (status) { status(tr("No visible samples to split.")); }
            return;
        }
        const int seed = static_cast<int>(seed_->value());
        service_->assign_reproducible_split(
            train_percent_->value(), validation_percent_->value(),
            test_percent_->value(), static_cast<std::uint32_t>(seed), false, scope);
        refresh_assignments();
        if (changed) { changed(); }
        if (status) {
            status(
            tr("Smart split applied to %1 visible sample(s) with seed %2; manual overrides were preserved.")
                .arg(static_cast<qulonglong>(scope.size())).arg(seed));
        }
    } catch (const std::exception& error) {
        QMessageBox::warning(this, tr("Cannot apply split"), QString::fromUtf8(error.what()));
    }
}

} // namespace studio
