#pragma once

#include "modules/execution/application/task_activity.h"

#include <QCoreApplication>
#include <QFrame>
#include <QHeaderView>
#include <QHBoxLayout>
#include <QLabel>
#include <QProgressBar>
#include <QTableWidget>
#include <QToolButton>
#include <QVBoxLayout>
#include <functional>

namespace studio {

class JobQueuePanel final : public QFrame {
    Q_DECLARE_TR_FUNCTIONS(studio::JobQueuePanel)
public:
    explicit JobQueuePanel(QWidget* parent) : QFrame(parent) {
        setObjectName("jobQueue");
        auto* layout = new QVBoxLayout(this);
        layout->setContentsMargins(8, 4, 8, 4);
        layout->setSpacing(4);
        auto* header = new QHBoxLayout;
        header->addWidget(new QLabel(tr("Job Queue"), this));
        summary_ = new QToolButton(this);
        summary_->setObjectName("queueToggle");
        summary_->setAutoRaise(true);
        summary_->setCheckable(true);
        header->addWidget(summary_);
        header->addStretch();
        auto* toggle = new QToolButton(this);
        toggle->setAutoRaise(true);
        toggle->setArrowType(Qt::UpArrow);
        header->addWidget(toggle);
        layout->addLayout(header);
        table_ = new QTableWidget(0, 5, this);
        table_->setObjectName("jobTable");
        table_->setHorizontalHeaderLabels({tr("Task"), tr("Type"), tr("Status"), tr("Progress"), tr("Actions")});
        table_->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
        table_->verticalHeader()->hide();
        table_->verticalHeader()->setDefaultSectionSize(32);
        table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
        table_->setSelectionMode(QAbstractItemView::NoSelection);
        table_->setShowGrid(false);
        table_->hide();
        layout->addWidget(table_);
        connect(toggle, &QToolButton::clicked, summary_, &QToolButton::toggle);
        connect(summary_, &QToolButton::toggled, this, [this, toggle](bool open) {
            toggle->setArrowType(open ? Qt::DownArrow : Qt::UpArrow);
            table_->setVisible(open);
        });
        display({});
    }

    std::function<void(quint64, QueueAction)> action;

    void display(const std::vector<QueueRow>& rows) {
        const int count = static_cast<int>(rows.size());
        const bool active = count && rows.front().state != QueueState::Pending;
        const QString status = active ? tr("1 %1").arg(label(rows.front().state)) : tr("0 Running");
        summary_->setText(tr("%1     %2 Pending").arg(status).arg(count - int(active)));
        // Progress updates leave buttons intact, including a button under the mouse.
        if (active && table_->rowCount() == count && ids_match(rows) &&
            state_ == rows.front().state && controllable_ == rows.front().controllable) {
            progress_->setValue(rows.front().percent);
            return;
        }
        table_->setRowCount(0);
        table_->setRowCount(count);
        table_->setFixedHeight(32 * qBound(1, count, 4) + table_->horizontalHeader()->sizeHint().height() + 4);
        for (int i = 0; i < count; ++i) {
            const QueueRow& row = rows[i];
            auto* name = new QTableWidgetItem(row.name);
            name->setData(Qt::UserRole, QVariant::fromValue(row.id));
            name->setToolTip(row.name);
            table_->setItem(i, 0, name);
            table_->setItem(i, 1, new QTableWidgetItem(row.training ? tr("Train") : tr("Infer")));
            table_->setItem(i, 2, new QTableWidgetItem(label(row.state)));
            auto* bar = new QProgressBar(table_);
            bar->setValue(row.percent);
            bar->setAlignment(Qt::AlignCenter);
            table_->setCellWidget(i, 3, bar);
            if (i == 0) {
                progress_ = bar;
                state_ = row.state;
                controllable_ = row.controllable;
            }
            auto* cell = new QWidget(table_);
            auto* buttons = new QHBoxLayout(cell);
            buttons->setContentsMargins(4, 0, 4, 0);
            buttons->setAlignment(Qt::AlignLeft);
            const auto add = [this, buttons, id = row.id](QString text, QString tip, QueueAction command) {
                auto* button = new QToolButton;
                button->setAutoRaise(true);
                button->setText(text);
                button->setToolTip(tip);
                button->setAccessibleName(tip);
                buttons->addWidget(button);
                connect(button, &QToolButton::clicked, this, [this, id, command] {
                    if (action) { action(id, command); }
                });
            };
            if (row.state == QueueState::Pending) {
                if (i > int(active)) { add("↑", tr("Move up"), QueueAction::MoveUp); }
                add("×", tr("Cancel"), QueueAction::Cancel);
            } else if (row.controllable && row.state != QueueState::Stopping) {
                if (row.state == QueueState::Paused) { add("▶", tr("Resume"), QueueAction::Resume); }
                if (row.state == QueueState::Running) { add("Ⅱ", tr("Pause"), QueueAction::Pause); }
                add("×", tr("Stop"), QueueAction::Stop);
            }
            table_->setCellWidget(i, 4, cell);
        }
    }

private:
    static QString label(QueueState state) {
        switch (state) {
        case QueueState::Running: return tr("Running");
        case QueueState::Pausing: return tr("Pausing");
        case QueueState::Paused: return tr("Paused");
        case QueueState::Stopping: return tr("Stopping");
        case QueueState::Pending: return tr("Pending");
        }
        return {};
    }

    bool ids_match(const std::vector<QueueRow>& rows) const {
        for (int i = 0; i < table_->rowCount(); ++i) {
            if (table_->item(i, 0)->data(Qt::UserRole).toULongLong() != rows[i].id) { return false; }
        }
        return true;
    }

    QToolButton* summary_;
    QTableWidget* table_;
    QProgressBar* progress_ = nullptr;
    QueueState state_ = QueueState::Pending;
    bool controllable_ = false;
};

} // namespace studio
