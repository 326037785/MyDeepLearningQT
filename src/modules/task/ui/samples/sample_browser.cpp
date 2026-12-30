#include "modules/task/ui/samples/sample_rows.h"
#include "modules/task/application/task_sample_policy.h"
#include "modules/task/ui/samples/sample_browser.h"

#include "modules/task/ui/samples/thumbnail_loader.h"
#include <QSignalBlocker>
#include <QLayout>
#include <QToolButton>
#include "modules/task/presentation/sample_presentation.h"
#include "modules/task/application/task_workspace_service.h"
#include <algorithm>
#include <array>
#include <set>
#include "modules/task/integration/exchange/annotation_exchange.h"
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <stdexcept>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPushButton>
#include <set>

namespace studio {

SampleBrowser::SampleBrowser(QWidget* parent) : QListWidget(parent) {
    filter_ = new SampleFilter(parent);
    filter_->changed = [this] { apply_filter(); };
    release_scope_ = new QToolButton(filter_);
    release_scope_->setObjectName("releaseResultsSubsetButton");
    release_scope_->setProperty("panelCommand", true);
    release_scope_->setAccessibleName(tr("Release Results subset"));
    release_scope_->setToolTip(tr("Release the Results subset and keep the current sample filters."));
    release_scope_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    release_scope_->setMinimumHeight(24);
    filter_->layout()->addWidget(release_scope_);
    release_scope_->hide();
    connect(release_scope_, &QToolButton::clicked, this, [this] {
        if (filter_->before_change && !filter_->before_change()) {
            return;
        }
        clear_transient_sample_ids();
    });
    attach_thumbnails(this, Qt::UserRole + 3);
    setTextElideMode(Qt::ElideMiddle);
    setUniformItemSizes(true);
    setSelectionMode(QAbstractItemView::ExtendedSelection);
    setContextMenuPolicy(Qt::CustomContextMenu);

    connect(this, &QListWidget::currentRowChanged, this, [this](int row) {
        if (changing_current_ || row < 0 || row >= count()) {
            return;
        }
        const int source_index = item(row)->data(Qt::UserRole + 1).toInt();
        const QString sample_id = item(row)->data(Qt::UserRole).toString();
        if (current_requested && !current_requested(source_index, sample_id)) {
            QSignalBlocker blocker(this);
            setCurrentRow(accepted_row_);
            return;
        }
        accepted_row_ = row;
    });

    connect(this, &QListWidget::customContextMenuRequested, this,
            [this](const QPoint& position) {
        QListWidgetItem* clicked = itemAt(position);
        if (!clicked) {
            return;
        }
        if (annotation_selection_) {
            if (!clicked->isSelected()) {
                clearSelection();
                clicked->setSelected(true);
                selection_anchor_ = row(clicked);
            }
        } else {
            setCurrentItem(clicked, clicked->isSelected()
                ? QItemSelectionModel::NoUpdate : QItemSelectionModel::ClearAndSelect);
        }

        const auto ids = selected_sample_ids();
        if ((!annotation_selection_ && currentItem() != clicked) || ids.empty()) {
            return;
        }
        QMenu menu(this);
        if (export_button_) {
            menu.addAction(tr("Export…"), this, [this, ids] { export_samples(ids); });
        }
        append_context_actions(menu, ids);
        if (!menu.actions().isEmpty()) {
            menu.exec(viewport()->mapToGlobal(position));
        }
    });
}

void SampleBrowser::enable_annotation_actions(bool allow_export) {
    annotation_selection_ = true;
    if (!allow_export || export_button_) {
        return;
    }
    export_button_ = new QToolButton(filter_);
    export_button_->setText(tr("Export…"));
    export_button_->setProperty("panelCommand", true);
    export_button_->setEnabled(false);
    filter_->layout()->addWidget(export_button_);
    connect(export_button_, &QToolButton::clicked, this, [this] {
        std::vector<std::string> ids;
        for (int i = 0; i < count(); ++i) {
            if (!isRowHidden(i)) {
                ids.push_back(item(i)->data(Qt::UserRole).toString().toStdString());
            }
        }
        export_samples(ids);
    });
}

void SampleBrowser::mousePressEvent(QMouseEvent* event) {
    selection_press_ = false;
    if (annotation_selection_ && event->button() == Qt::RightButton) {
        selection_press_ = true;
        return;
    }
    if (annotation_selection_ && event->button() == Qt::LeftButton) {
        QListWidgetItem* hit = itemAt(event->pos());
        const int target = hit ? row(hit) : -1;
        const bool ctrl = event->modifiers().testFlag(Qt::ControlModifier);
        selection_press_ = ctrl || event->modifiers().testFlag(Qt::ShiftModifier);
        if (event->modifiers().testFlag(Qt::ShiftModifier)) {
            if (hit) {
                if (selection_anchor_ < 0) {
                    selection_anchor_ = currentRow() < 0 ? target : currentRow();
                }
                if (!ctrl) {
                    clearSelection();
                }
                for (int i = std::min(target, selection_anchor_); i <= std::max(target, selection_anchor_); ++i) {
                    if (!isRowHidden(i)) {
                        item(i)->setSelected(true);
                    }
                }
            }
            return;
        }
        selection_anchor_ = target;
        if (ctrl) {
            if (hit) {
                hit->setSelected(!hit->isSelected());
            }
            return;
        }
    }
    QListWidget::mousePressEvent(event);
}

void SampleBrowser::mouseReleaseEvent(QMouseEvent* event) {
    if (selection_press_) {
        selection_press_ = false;
        return;
    }
    QListWidget::mouseReleaseEvent(event);
}

void SampleBrowser::keyPressEvent(QKeyEvent* event) {
    if (annotation_selection_ && hasFocus() && event->matches(QKeySequence::SelectAll)) {
        for (int i = 0; i < count(); ++i) {
            item(i)->setSelected(!isRowHidden(i));
        }
        return;
    }
    QListWidget::keyPressEvent(event);
}

void SampleBrowser::export_samples(const std::vector<std::string>& ids) {
    if (!service_ || ids.empty()) {
        return;
    }
    if (service_->task().task != "sg") {
        QMessageBox::warning(this, tr("Export"), tr("Native and LabelMe support segmentation only."));
        return;
    }
    if (filter_->before_change && !filter_->before_change()) {
        return;
    }
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Export %1 samples").arg(ids.size()));
    QFormLayout form(&dialog);
    QComboBox format;
    format.addItems({"Native", "LabelMe"});
    form.addRow(tr("Format"), &format);
    QLabel note(tr("LabelMe stores used class names and pixels only. Class IDs, order, colors, "
                   "unused classes and splits are omitted. Requires a mask-capable reader."));
    note.setWordWrap(true);
    note.hide();
    form.addRow(&note);
    connect(&format, QOverload<int>::of(&QComboBox::currentIndexChanged), &note,
            [&note](int index) { note.setVisible(index == 1); });
    QLineEdit path;
    QPushButton browse(tr("Directory…"));
    form.addRow(&browse, &path);
    connect(&browse, &QPushButton::clicked, &dialog, [&] {
        const QString dir = QFileDialog::getExistingDirectory(&dialog, tr("Export directory"));
        if (!dir.isEmpty()) {
            path.setText(dir);
        }
    });
    QDialogButtonBox buttons(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    form.addRow(&buttons);
    buttons.button(QDialogButtonBox::Ok)->setEnabled(false);
    connect(&path, &QLineEdit::textChanged, &buttons, [&buttons](const QString& text) {
        buttons.button(QDialogButtonBox::Ok)->setEnabled(!text.trimmed().isEmpty());
    });
    connect(&buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(&buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (!dialog.exec() || path.text().trimmed().isEmpty()) {
        return;
    }
    try {
        const TaskDatasetBinding& binding = service_->binding();
        TaskDatasetBinding subset;
        subset.classes = binding.classes;
        subset.preprocessing = binding.preprocessing;
        subset.split_settings = binding.split_settings;
        const std::set<std::string> wanted(ids.begin(), ids.end());
        for (const TaskSampleBinding& sample : binding.samples) {
            if (wanted.count(sample.sample_id)) {
                subset.samples.push_back(sample);
            }
        }
        if (subset.samples.size() != ids.size()) {
            throw std::runtime_error("Sample list changed. Please retry.");
        }
        AnnotationExchange::export_task(subset, path.text().trimmed(), format.currentIndex() == 0
            ? AnnotationExchangeFormat::StudioNative : AnnotationExchangeFormat::LabelMe);
        QMessageBox::information(this, tr("Export"), tr("Exported %1 samples.").arg(ids.size()));
    } catch (const std::exception& error) {
        QMessageBox::warning(this, tr("Export"), QString::fromUtf8(error.what()));
    }
}

void SampleBrowser::bind_filter(TaskWorkspaceService* service, SampleFilterState* state) {
    service_ = service;
    transient_scope_active_ = false;
    transient_sample_ids_.clear();
    transient_focus_sample_id_.clear();
    filter_->bind(service, state);
    release_scope_->hide();
}

void SampleBrowser::set_transient_sample_ids(const QSet<QString>& sample_ids,
                                             const QString& focus_sample_id) {
    transient_scope_active_ = true;
    transient_sample_ids_ = sample_ids;
    transient_focus_sample_id_ = focus_sample_id;
    release_scope_->setText(tr("Results subset (%1) · Release").arg(transient_sample_ids_.size()));
    release_scope_->show();
}

void SampleBrowser::clear_transient_sample_ids(bool apply) {
    if (!transient_scope_active_) {
        return;
    }
    transient_scope_active_ = false;
    transient_sample_ids_.clear();
    transient_focus_sample_id_.clear();
    release_scope_->hide();
    if (apply) {
        apply_filter();
    }
}

int SampleBrowser::adjacent_row(int direction) const {
    for (int i = currentRow() + direction; i >= 0 && i < count(); i += direction) {
        if (!isRowHidden(i)) {
            return i;
        }
    }
    return -1;
}

std::vector<std::string> SampleBrowser::visible_sample_ids() const {
    std::vector<std::string> ids;
    for (int row = 0; row < count(); ++row) {
        if (!isRowHidden(row)) {
            ids.push_back(item(row)->data(Qt::UserRole).toString().toStdString());
        }
    }
    return ids;
}

void SampleBrowser::move_visible(int direction) {
    const int row = adjacent_row(direction);
    if (row >= 0) {
        setCurrentRow(row);
    }
}

void SampleBrowser::apply_filter(bool notify) {
    if (!service_ || service_->source_node_id() == 0) {
        return;
    }
    const QSignalBlocker blocker(this);
    const int previous = currentRow();
    QHash<QString, const TaskSampleBinding*> samples;
    for (const TaskSampleBinding& sample : service_->binding().samples) {
        samples.insert(QString::fromStdString(sample.sample_id), &sample);
    }
    bool any_visible = false;
    int focus_row = -1;
    for (int i = 0; i < count(); ++i) {
        QListWidgetItem* entry = item(i);
        const QString sample_id = entry->data(Qt::UserRole).toString();
        const TaskSampleBinding* sample = samples.value(sample_id, nullptr);
        const bool visible = sample && filter_->matches(*sample) &&
            (!transient_scope_active_ || transient_sample_ids_.contains(sample_id));
        any_visible |= visible;
        const bool hidden = !visible;
        if (visible && transient_scope_active_ && sample_id == transient_focus_sample_id_) {
            focus_row = i;
        }
        if (sample) {
            const QString old_split = entry->data(Qt::UserRole + 4).toString();
            const QString split = split_label(sample->split);
            if (!old_split.isEmpty() && old_split != split && entry->text().endsWith(old_split)) {
                entry->setText(entry->text().chopped(old_split.size()) + split);
                entry->setData(Qt::UserRole + 4, split);
            }
        }
        if (hidden && entry->isSelected()) {
            entry->setSelected(false);
        }
        if (entry->isHidden() != hidden) {
            entry->setHidden(hidden);
        }
    }
    if (export_button_) {
        export_button_->setEnabled(any_visible);
    }
    selection_anchor_ = -1;
    if (focus_row >= 0 || previous < 0 || isRowHidden(previous)) {
        int next = focus_row;
        if (next < 0) {
            next = adjacent_row(1);
        }
        if (next < 0) {
            next = adjacent_row(-1);
        }
        setCurrentRow(next, focus_row >= 0 || selectedItems().isEmpty()
            ? QItemSelectionModel::ClearAndSelect : QItemSelectionModel::NoUpdate);
        accepted_row_ = next;
        if (notify && current_requested && previous != next) {
            current_requested(current_source_index(), current_sample_id());
        }
    }
    transient_focus_sample_id_.clear();
    if (visibility_changed) {
        visibility_changed();
    }
}

void SampleBrowser::set_entries(const std::vector<SampleBrowserEntry>& entries) {
    const QString previous = current_sample_id();
    QStringList ids;
    for (const auto& entry : entries) {
        ids.append(QString::fromStdString(entry.sample_id));
    }
    const QSignalBlocker blocker(this);
    changing_current_ = true;
    const QPersistentModelIndex anchor = reconcile_sample_rows(this, ids, Qt::UserRole);
    int row = 0;
    for (const auto& entry : entries) {
        QString second_line = entry.annotation_state;
        if (!entry.split_state.isEmpty()) {
            if (!second_line.isEmpty()) {
                second_line += QStringLiteral(" · ");
            }
            second_line += entry.split_state;
        }
        QListWidgetItem* item = this->item(row);
        item->setText(second_line.isEmpty()
            ? entry.display_name : entry.display_name + QStringLiteral("\n") + second_line);
        item->setData(Qt::UserRole, ids[row++]);
        if (item->data(Qt::UserRole + 3).toString() != entry.image_path) {
            item->setIcon(QIcon());
        }
        item->setData(Qt::UserRole + 1, entry.source_index);
        item->setData(Qt::UserRole + 4, entry.split_state);
        item->setToolTip(entry.tooltip);
        item->setSizeHint(QSize(0, 64));
        item->setData(Qt::UserRole + 3, entry.image_path);
    }
    changing_current_ = false;
    if (!previous.isEmpty() && current_sample_id() != previous) {
        const int current = ids.indexOf(previous);
        if (current >= 0) {
            setCurrentRow(current, QItemSelectionModel::NoUpdate);
        }
    }
    if (currentRow() < 0 && count() > 0) {
        setCurrentRow(0);
    }
    accepted_row_ = currentRow();
    apply_filter(false);
    if (anchor.isValid() && !isRowHidden(anchor.row())) {
        restore_sample_anchor(this, anchor);
    }
}

void SampleBrowser::update_entry_state(int source_index,
                        const QString& display_name,
                        const QString& annotation_state,
                        const QString& split_state,
                        const QString& tooltip) {
    QListWidgetItem* value = item(source_index);
    if (!value || value->data(Qt::UserRole + 1).toInt() != source_index) {
        value = nullptr;
        for (int row = 0; row < count(); ++row) {
            if (item(row)->data(Qt::UserRole + 1).toInt() == source_index) {
                value = item(row);
                break;
            }
        }
    }
    if (!value) {
        return;
    }
    QString second_line = annotation_state;
    if (!split_state.isEmpty()) {
        if (!second_line.isEmpty()) {
            second_line += QStringLiteral(" · ");
        }
        second_line += split_state;
    }
    value->setData(Qt::UserRole + 4, split_state);
    value->setText(second_line.isEmpty()
        ? display_name
        : display_name + QStringLiteral("\n") + second_line);
    if (!tooltip.isNull()) {
        value->setToolTip(tooltip);
    }
}

std::vector<std::string> SampleBrowser::selected_sample_ids() const {
    std::vector<std::string> ids;
    ids.reserve(static_cast<size_t>(selectedItems().size()));
    for (const QListWidgetItem* item : selectedItems()) {
        if (item->isHidden()) {
            continue;
        }
        ids.push_back(item->data(Qt::UserRole).toString().toStdString());
    }
    return ids;
}

QString SampleBrowser::current_sample_id() const {
    return currentItem() ? currentItem()->data(Qt::UserRole).toString() : QString{};
}

int SampleBrowser::current_source_index() const {
    return currentItem() ? currentItem()->data(Qt::UserRole + 1).toInt() : -1;
}

void SampleBrowser::set_current_sample_id(const QString& sample_id) {
    for (int row = 0; row < count(); ++row) {
        if (item(row)->data(Qt::UserRole).toString() == sample_id) {
            set_current_row_silently(row);
            return;
        }
    }
}

void SampleBrowser::set_current_source_index(int source_index) {
    for (int row = 0; row < count(); ++row) {
        if (item(row)->data(Qt::UserRole + 1).toInt() == source_index) {
            set_current_row_silently(row);
            return;
        }
    }
}

void SampleBrowser::set_current_row_silently(int row) {
    QSignalBlocker blocker(this);
    setCurrentRow(row);
    accepted_row_ = row;
}

bool SampleBrowser::activate_sample_id(const QString& sample_id) {
    for (int row = 0; row < count(); ++row) {
        QListWidgetItem* entry = item(row);
        if (entry->data(Qt::UserRole).toString() != sample_id) {
            continue;
        }
        if (isRowHidden(row)) {
            return false;
        }
        const bool changed = currentRow() != row;
        if (changed) {
            setCurrentRow(row);
        }
        scrollToItem(entry, QAbstractItemView::PositionAtCenter);
        if (current_sample_id() != sample_id) {
            return false;
        }
        if (!changed && current_requested) {
            return current_requested(current_source_index(), sample_id);
        }
        return true;
    }
    return false;
}

void SampleBrowser::append_context_actions(QMenu& menu, const std::vector<std::string>& ids) {
    if (split_requested) {
        auto* split_menu = menu.addMenu(tr("Assign split"));
        std::array<bool, 3> allowed{true, true, true};
        if (service_) {
            const TaskSamplePolicy policy(service_->task().task);
            const std::set<std::string> selected(ids.begin(), ids.end());
            for (const TaskSampleBinding& sample : service_->binding().samples) {
                if (selected.count(sample.sample_id) == 0) {
                    continue;
                }
                const SplitEligibility eligibility = policy.split_eligibility(sample);
                for (size_t i = 0; i < allowed.size(); ++i) {
                    allowed[i] = allowed[i] && eligibility.allowed[i];
                }
            }
        }
        size_t index = 0;
        for (const auto& option : {
                 std::pair<const char*, const char*>("Train", "train"),
                 {"Validation", "validation"}, {"Test", "test"}}) {
            auto* action = split_menu->addAction(tr(option.first));
            action->setEnabled(allowed[index++]);
            connect(action, &QAction::triggered, this,
                    [this, ids, value = std::string(option.second)] {
                split_requested(ids, value);
            });
        }
    }
    if (extend_context_menu) {
        extend_context_menu(menu, ids);
    }
}

} // namespace studio
