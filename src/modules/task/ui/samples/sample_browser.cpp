#include "modules/task/ui/samples/sample_rows.h"
#include "modules/task/ui/samples/sample_browser.h"

#include "modules/task/ui/samples/thumbnail_loader.h"
#include <QSignalBlocker>
#include <algorithm>

namespace studio {

SampleBrowser::SampleBrowser(QWidget* parent) : QListWidget(parent) {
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
        setCurrentItem(clicked, clicked->isSelected()
            ? QItemSelectionModel::NoUpdate : QItemSelectionModel::ClearAndSelect);

        const auto ids = selected_sample_ids();
        if (currentItem() != clicked || ids.empty()) {
            return;
        }
        QMenu menu(this);
        append_context_actions(menu, ids);
        if (!menu.actions().isEmpty()) {
            menu.exec(viewport()->mapToGlobal(position));
        }
    });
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
    restore_sample_anchor(this, anchor);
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

void SampleBrowser::append_context_actions(QMenu& menu, const std::vector<std::string>& ids) {
    if (split_requested) {
        auto* split_menu = menu.addMenu(tr("Assign split"));
        for (const auto& option : {
                 std::pair<const char*, const char*>("Train", "train"),
                 {"Validation", "validation"}, {"Test", "test"},
                 {"Unassigned", "unassigned"}}) {
            auto* action = split_menu->addAction(tr(option.first));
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
