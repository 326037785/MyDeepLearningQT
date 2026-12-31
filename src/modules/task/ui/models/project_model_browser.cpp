#include "modules/task/ui/models/project_model_browser.h"

#include "common/ui/icon_provider.h"
#include "modules/model_management/ui/weight_conversion_popup.h"
#include <QGuiApplication>
#include <QScreen>

#include "common/ui/ui_metrics.h"

#include <QAbstractItemView>
#include <QAction>
#include <QStyledItemDelegate>
#include <QPainter>
#include <QKeyEvent>
#include <QMenu>
#include <QMessageBox>
#include <QCoreApplication>
#include <QDialog>
#include <QHeaderView>
#include <QHBoxLayout>
#include <QLabel>
#include <QSizePolicy>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <algorithm>
#include <map>
#include <set>
#include <array>

namespace studio {

namespace {
constexpr int Branches = Qt::UserRole + 1;
constexpr int Labels = Qt::UserRole + 2;

QString grid_text(const char* text) {
    return QCoreApplication::translate("studio::ProjectModelBrowser", text);
}

class ModelGridDelegate final : public QStyledItemDelegate {
public:
    explicit ModelGridDelegate(QTreeWidget* table) : QStyledItemDelegate(table), table_(table) {}

    QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override {
        const int height = UiMetrics::for_widget(table_).control_height + ThemeTokens::Space3;
        const int padding = index.column() ? ThemeTokens::Space5 : ThemeTokens::Space3;
        const int width = option.fontMetrics.horizontalAdvance(index.data().toString()) + 2 * padding;
        return QSize(width, height);
    }

    void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override {
        const QModelIndex key = index.sibling(index.row(), 0);
        const bool row = table_->selectionModel()->isSelected(key);
        const bool branch = index.column() && !index.data(Qt::UserRole).toString().isEmpty();
        const bool active = branch && (table_->selectionModel()->isSelected(index) ||
            (row && index.column() == 1 && table_->selectionModel()->selectedIndexes().size() == 1));
        const QRect bounds = option.rect;
        painter->save();
        painter->setClipRect(bounds);
        if (row || option.state.testFlag(QStyle::State_MouseOver)) {
            painter->fillRect(bounds, row ? QColor("#E8F6F1") : QColor("#F3F8F8"));
        }
        painter->setPen(QColor("#EDF1F3"));
        painter->drawLine(bounds.bottomLeft(), bounds.bottomRight());
        if (index.column()) {
            painter->drawLine(bounds.topLeft(), bounds.bottomLeft());
        }
        QRect text = bounds.adjusted(ThemeTokens::Space3, 0, -ThemeTokens::Space3, 0);
        if (branch) {
            painter->setRenderHint(QPainter::Antialiasing);
            painter->setPen(Qt::NoPen);
            painter->setBrush(active ? QColor("#C5E7DC") : row ? QColor("#E8F6F1") : QColor("#F3F6F8"));
            const int gap = ThemeTokens::Space1;
            painter->drawRoundedRect(bounds.adjusted(gap, gap, -gap, -gap), gap, gap);
            if (index.data(Branches).toStringList().size() > 1) {
                text.adjust(0, 0, -ThemeTokens::Space3, 0);
                const QPoint center(text.right() + gap, bounds.center().y());
                painter->setPen(QColor("#536775"));
                painter->drawLine(center + QPoint(-gap, -2), center + QPoint(0, 2));
                painter->drawLine(center + QPoint(0, 2), center + QPoint(gap, -2));
            }
        }
        painter->setPen(active ? QColor("#006F5D") : !branch && index.column()
            ? QColor("#87999C") : option.palette.color(QPalette::Text));
        painter->drawText(text, index.column() ? Qt::AlignCenter : Qt::AlignLeft | Qt::AlignVCenter,
                          option.fontMetrics.elidedText(index.data().toString(), Qt::ElideRight, text.width()));
        painter->restore();
    }

private:
    QTreeWidget* table_;
};
} // namespace

ProjectModelBrowser::ProjectModelBrowser(QWidget* parent) : QWidget(parent) {
    setObjectName("projectModelBrowser");
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(ThemeTokens::Space2);
    auto* header = new QHBoxLayout;
    auto* title = new QLabel(grid_text("Models"), this);
    title->setProperty("sectionTitle", true);
    header->addWidget(title);
    header->addStretch();
    root->addLayout(header);

    management_menu_ = new QMenu(this);
    const auto action = [this, header](const QString& name, const QString& icon, const QString& label) {
        QAction* item = management_menu_->addAction(IconProvider::icon(icon), label);
        item->setObjectName("projectModel" + name + "Action");
        auto* button = new QToolButton(this);
        button->setObjectName("projectModel" + name + "Button");
        button->setDefaultAction(item);
        button->setToolButtonStyle(Qt::ToolButtonIconOnly);
        button->setAccessibleName(label);
        header->addWidget(button);
        return item;
    };
    import_ = action("Import", "add", tr("Import model…"));
    convert_ = action("Convert", "convert", grid_text("Convert model…"));
    convert_button_ = findChild<QToolButton*>("projectModelConvertButton");
    export_ = action("Export", "export", grid_text("Export selection…"));
    delete_ = action("Delete", "trash", grid_text("Delete selection…"));
    rename_ = management_menu_->addAction(grid_text("Rename model…"));
    rename_->setObjectName("projectModelRenameAction");
    details_ = new QToolButton(this);
    details_->setObjectName("projectModelDetailsButton");
    connect(details_, &QToolButton::clicked, this, &ProjectModelBrowser::open_details);
    IconProvider::configure(details_, "eye", tr("Model details"), 18);
    header->addWidget(details_);

    table_ = new QTreeWidget(this);
    table_->setObjectName("projectModelBrowserList");
    table_->setHeaderLabels({tr("Model"), tr("LibTorch"), tr("ONNX"), tr("OpenVINO"), tr("TensorRT")});
    table_->setRootIsDecorated(false);
    table_->setMouseTracking(true);
    table_->setItemDelegate(new ModelGridDelegate(table_));
    table_->setSelectionMode(QAbstractItemView::NoSelection);
    table_->setSelectionBehavior(QAbstractItemView::SelectItems);
    table_->setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
    table_->header()->setStretchLastSection(false);
    table_->header()->setSectionsMovable(false);
    table_->header()->setSectionsClickable(true);
    table_->header()->setMinimumSectionSize(table_->fontMetrics().horizontalAdvance("FP32") + ThemeTokens::Space5);
    table_->header()->setSectionResizeMode(QHeaderView::Fixed);
    table_->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    for (int column = 1; column < table_->columnCount(); ++column) {
        table_->headerItem()->setTextAlignment(column, Qt::AlignCenter);
    }
    table_->viewport()->installEventFilter(this);
    table_->installEventFilter(this);
    root->addWidget(table_, 1);
    auto* footer = new QHBoxLayout;
    count_ = new QLabel(this);
    selected_count_ = new QLabel(this);
    footer->addWidget(count_);
    footer->addStretch();
    footer->addWidget(selected_count_);
    root->addLayout(footer);

    connect(table_->header(), &QHeaderView::sectionClicked, this, [this](int column) {
        if (column == 0 && multi_) {
            select_all_models();
        }
    });
    connect(import_, &QAction::triggered, this, [this] {
        if (import_requested) {
            import_requested();
        }
    });
    connect(convert_, &QAction::triggered, this, [this] {
        const auto* model = current_model();
        if (!model || !row_selected()) {
            return;
        }
        const ModelWeightSelection selection = selected_weights();
        if (selection.empty()) {
            QMessageBox::information(this, grid_text("Convert model…"), grid_text("This model has no LibTorch weights."));
            return;
        }
        const auto& [model_id, weight_id] = selection.front();
        const auto* source = jocelin::model::find_weight(*model, weight_id.toStdString());
        if (!source) {
            return;
        }
        WeightConversionPopup popup(*model, *source, convert_button_);
        popup.adjustSize();
        const QPoint position = convert_button_->mapToGlobal(QPoint(0, convert_button_->height()));
        QScreen* screen = QGuiApplication::screenAt(position);
        if (screen) {
            const QRect bounds = screen->availableGeometry();
            popup.move(qBound(bounds.left(), position.x(), qMax(bounds.left(), bounds.right() - popup.width() + 1)),
                       qBound(bounds.top(), position.y(), qMax(bounds.top(), bounds.bottom() - popup.height() + 1)));
        } else {
            popup.move(position);
        }
        if (popup.exec() == QDialog::Accepted && convert_weight_requested) {
            convert_weight_requested(model_id, weight_id, popup.target_format());
        }
    });
    connect(rename_, &QAction::triggered, this, [this] {
        if (rename_requested) {
            rename_requested(current_model_id());
        }
    });
    connect(export_, &QAction::triggered, this, [this] {
        ModelWeightSelection weights;
        for (const QModelIndex& index : table_->selectionModel()->selectedIndexes()) {
            const auto& model = models_[index.row()];
            const QString id = QString::fromStdString(model.id);
            if (index.column() == 0) {
                for (const auto& weight : model.weights) {
                    weights.emplace_back(id, QString::fromStdString(weight.id));
                }
            } else {
                weights.emplace_back(id, index.data(Qt::UserRole).toString());
            }
        }
        if (export_requested && !weights.empty()) {
            export_requested(weights);
        }
    });
    connect(delete_, &QAction::triggered, this, [this] {
        if (row_selected()) {
            QStringList ids;
            for (const QModelIndex& key : table_->selectionModel()->selectedIndexes()) {
                ids.append(key.data(Qt::UserRole).toString());
            }
            if (delete_models_requested) {
                delete_models_requested(ids);
            }
        } else if (delete_model_weights_requested) {
            delete_model_weights_requested(selected_weights());
        }
    });
    update_actions();
}

void ProjectModelBrowser::select_all_models() {
    if (models_.empty()) {
        return;
    }
    anchor_ = table_->model()->index(0, 0);
    table_->viewport()->update();
    table_->selectionModel()->select(QItemSelection(anchor_, table_->model()->index(table_->topLevelItemCount() - 1, 0)),
                                     QItemSelectionModel::ClearAndSelect);
    selection_updated_by_user();
}

void ProjectModelBrowser::select_range(const QModelIndex& index, Qt::KeyboardModifiers modifiers, bool dragging) {
    const bool rows = index.column() == 0;
    if (!dragging && rows && model_for_training_) {
        const auto* source = jocelin::model::find_training_weight(models_[index.row()]);
        if (source) {
            auto* item = table_->topLevelItem(index.row());
            const QString id = QString::fromStdString(source->id);
            item->setData(1, Qt::UserRole, id);
            item->setText(1, precision_label(source->precision));
        }
    }
    const bool extend = multi_ && (dragging || modifiers.testFlag(Qt::ShiftModifier)) &&
        anchor_.isValid() && (rows == (anchor_.column() == 0));
    if (!extend) {
        anchor_ = index;
    }
    QItemSelection range;
    for (int row = qMin(index.row(), anchor_.row()); row <= qMax(index.row(), anchor_.row()); ++row) {
        for (int col = qMin(index.column(), anchor_.column()); col <= qMax(index.column(), anchor_.column()); ++col) {
            const QModelIndex cell = table_->model()->index(row, col);
            if (!cell.data(Qt::UserRole).toString().isEmpty()) {
                range.select(cell, cell);
            }
        }
    }
    if (!dragging) {
        before_drag_.clear();
        if (multi_ && modifiers.testFlag(Qt::ControlModifier) && rows == row_selected()) {
            before_drag_ = table_->selectionModel()->selection();
        }
    }
    QItemSelection selection = range;
    if (!before_drag_.empty()) {
        selection.merge(before_drag_, QItemSelectionModel::Toggle);
    }
    table_->selectionModel()->setCurrentIndex(index, QItemSelectionModel::NoUpdate);
    table_->selectionModel()->select(selection, QItemSelectionModel::ClearAndSelect);
    table_->viewport()->update();
    update_actions();
}

bool ProjectModelBrowser::eventFilter(QObject* watched, QEvent* event) {
    if (watched == table_ && event->type() == QEvent::KeyPress) {
        auto* key = static_cast<QKeyEvent*>(event);
        if (key->matches(QKeySequence::SelectAll) && multi_) {
            select_all_models();
        } else if (key->key() == Qt::Key_Escape) {
            clear_selection();
            selection_updated_by_user();
        } else if (key->key() == Qt::Key_Delete && delete_->isEnabled()) {
            delete_->trigger();
        } else if (key->key() == Qt::Key_F2 && rename_->isEnabled()) {
            rename_->trigger();
        } else if (key->key() >= Qt::Key_Left && key->key() <= Qt::Key_Down) {
            const QModelIndex current = table_->currentIndex();
            const int row = qMax(0, current.row()) + (key->key() == Qt::Key_Down) - (key->key() == Qt::Key_Up);
            const int col = qMax(0, current.column()) + (key->key() == Qt::Key_Right) - (key->key() == Qt::Key_Left);
            const QModelIndex next = table_->model()->index(row, col);
            if (next.isValid()) {
                select_range(next, key->modifiers(), false);
                table_->scrollTo(next);
                selection_updated_by_user();
            }
        } else {
            return QWidget::eventFilter(watched, event);
        }
        return true;
    }
    if (watched != table_->viewport()) {
        return QWidget::eventFilter(watched, event);
    }
    if (event->type() == QEvent::Resize) {
        fit_columns();
    }
    if (event->type() == QEvent::ContextMenu && management_actions_enabled_) {
        auto* context = static_cast<QContextMenuEvent*>(event);
        const QModelIndex index = table_->indexAt(context->pos());
        if (context->reason() == QContextMenuEvent::Mouse && index.isValid() &&
            index.data(Qt::UserRole).toString().isEmpty()) {
            return true;
        }
        management_menu_->popup(context->globalPos());
        return true;
    }
    if (event->type() == QEvent::MouseButtonPress || event->type() == QEvent::MouseButtonDblClick) {
        auto* mouse = static_cast<QMouseEvent*>(event);
        const QModelIndex index = table_->indexAt(mouse->pos());
        if (!index.isValid()) {
            clear_selection();
            selection_updated_by_user();
            return true;
        }
        if (mouse->button() == Qt::RightButton && table_->selectionModel()->isSelected(index)) {
            return true;
        }
        table_->setFocus();
        if (event->type() == QEvent::MouseButtonDblClick && index.column() == 0) {
            open_details();
            return true;
        }
        if (index.column() && index.data(Qt::UserRole).toString().isEmpty() &&
            !mouse->modifiers().testFlag(Qt::ShiftModifier)) {
            return true;
        }
        select_range(index, mouse->button() == Qt::RightButton ? Qt::NoModifier : mouse->modifiers(), false);
        dragging_ = mouse->button() == Qt::LeftButton;
        if (dragging_ && !mouse->modifiers() && index.data(Branches).toStringList().size() > 1 &&
            (event->type() == QEvent::MouseButtonDblClick ||
             mouse->pos().x() >= table_->visualRect(index).right() - ThemeTokens::Space5)) {
            dragging_ = false;
            choose_branch(index);
        } else if (!dragging_) {
            selection_updated_by_user();
        }
        return true;
    }
    if (dragging_ && event->type() == QEvent::MouseMove && multi_) {
        const QModelIndex index = table_->indexAt(static_cast<QMouseEvent*>(event)->pos());
        if (index.isValid() && anchor_.isValid()) {
            const int column = anchor_.column() == 0 ? 0 : qMax(1, index.column());
            select_range(index.sibling(index.row(), column), Qt::NoModifier, true);
        }
        return true;
    }
    if (dragging_ && event->type() == QEvent::MouseButtonRelease) {
        dragging_ = false;
        selection_updated_by_user();
        return true;
    }
    return QWidget::eventFilter(watched, event);
}

void ProjectModelBrowser::choose_branch(const QModelIndex& index) {
    const QPersistentModelIndex cell(index);
    QMenu menu(this);
    const QStringList ids = index.data(Branches).toStringList();
    const QStringList labels = index.data(Labels).toStringList();
    for (int i = 0; i < ids.size(); ++i) {
        menu.addAction(labels[i] + " · " + ids[i])->setData(i);
    }
    QAction* chosen = menu.exec(table_->viewport()->mapToGlobal(table_->visualRect(index).bottomLeft()));
    if (chosen && cell.isValid()) {
        const int i = chosen->data().toInt();
        table_->model()->setData(cell, ids[i], Qt::UserRole);
        table_->model()->setData(cell, labels[i], Qt::DisplayRole);
    }
    selection_updated_by_user();
}

void ProjectModelBrowser::selection_updated_by_user() {
    update_actions();
    const QString id = current_model_id();
    const ModelWeightSelection weights = selected_weights();
    if (weight_branch_selection_changed && weights.size() == 1) {
        weight_branch_selection_changed(id, weights.front().second);
    } else if (selection_changed && !id.isEmpty()) {
        selection_changed(id);
    }
    if (selection_updated) {
        selection_updated();
    }
}

void ProjectModelBrowser::fit_columns() {
    QHeaderView* header = table_->header();
    const QFontMetrics metrics = table_->fontMetrics();
    const int available = table_->viewport()->width();
    int model_width = header->sectionSizeHint(0);
    for (const auto& model : models_) {
        model_width = qMax(model_width, metrics.horizontalAdvance(QString::fromStdString(model.name)) + ThemeTokens::Space5);
    }
    // Leave room for long names while sharing surplus width with every backend.
    model_width = qBound(header->minimumSectionSize(), model_width, qMax(header->minimumSectionSize(), available / 2));
    std::array<int, 4> widths{};
    int extra = available - model_width;
    for (int col = 1; col <= 4; ++col) {
        int width = header->sectionSizeHint(col) + ThemeTokens::Space2;
        for (int row = 0; row < table_->topLevelItemCount(); ++row) {
            const auto* item = table_->topLevelItem(row);
            const int arrow = item->data(col, Branches).toStringList().size() > 1 ? ThemeTokens::Space4 : 0;
            width = qMax(width, metrics.horizontalAdvance(item->text(col)) + ThemeTokens::Space5 + arrow);
        }
        widths[col - 1] = width;
        extra -= width;
    }
    for (int col = 1; col <= 4; ++col) {
        header->resizeSection(col, widths[col - 1] + qMax(0, extra) / 6);
    }
}

void ProjectModelBrowser::set_models(const std::vector<jocelin::model::ModelEntry>& models) {
    std::map<std::pair<QString, int>, QString> displayed;
    for (int r = 0; r < table_->topLevelItemCount(); ++r) {
        const auto* item = table_->topLevelItem(r);
        for (int c = 1; c < table_->columnCount(); ++c) {
            displayed[{item->data(0, Qt::UserRole).toString(), c}] = item->data(c, Qt::UserRole).toString();
        }
    }
    std::set<std::pair<QString, QString>> selected;
    for (const QModelIndex& index : table_->selectionModel()->selectedIndexes()) {
        selected.emplace(index.sibling(index.row(), 0).data(Qt::UserRole).toString(),
                         index.column() ? index.data(Qt::UserRole).toString() : QString{});
    }
    dragging_ = false;
    before_drag_.clear();
    table_->clear();
    models_ = models;
    QItemSelection restore;
    for (const auto& model : models_) {
        const QString id = QString::fromStdString(model.id);
        auto* item = new QTreeWidgetItem(table_);
        item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
        item->setText(0, QString::fromStdString(model.name));
        item->setData(0, Qt::UserRole, id);
        item->setToolTip(0, item->text(0));
        for (int col = 0; col < table_->columnCount(); ++col) {
            QString weight_id;
            if (col) {
                QStringList ids;
                QStringList labels;
                for (const auto& weight : model.weights) {
                    if (column_for_weight_format(weight.format) == col) {
                        ids.append(QString::fromStdString(weight.id));
                        labels.append(precision_label(weight.precision));
                    }
                }
                if (ids.isEmpty()) {
                    item->setText(col, QStringLiteral("—"));
                    continue;
                }
                const int pos = qMax(0, ids.indexOf(displayed[{id, col}]));
                weight_id = ids[pos];
                item->setData(col, Branches, ids);
                item->setData(col, Labels, labels);
                item->setData(col, Qt::UserRole, weight_id);
                item->setText(col, labels[pos]);
                item->setToolTip(col, ids.join("\n"));
            }
            if (selected.count({id, weight_id})) {
                const QModelIndex index = table_->model()->index(table_->topLevelItemCount() - 1, col);
                restore.select(index, index);
            }
        }
    }
    fit_columns();
    table_->selectionModel()->select(restore, QItemSelectionModel::ClearAndSelect);
    if (!restore.isEmpty()) {
        anchor_ = restore.first().topLeft();
        table_->selectionModel()->setCurrentIndex(anchor_, QItemSelectionModel::NoUpdate);
    } else if (!multi_ && !models_.empty()) {
        set_current_model_id(QString::fromStdString(models_.back().id));
    }
    update_actions();
    refresh_details();
}

bool ProjectModelBrowser::multiple_selected() const {
    return table_->selectionModel()->selectedIndexes().size() > 1;
}

bool ProjectModelBrowser::row_selected() const {
    const QModelIndexList selection = table_->selectionModel()->selectedIndexes();
    return !selection.empty() && selection.first().column() == 0;
}

QString ProjectModelBrowser::current_model_id() const {
    const auto* model = current_model();
    return model ? QString::fromStdString(model->id) : QString{};
}

const jocelin::model::ModelEntry* ProjectModelBrowser::current_model() const {
    const QModelIndexList selection = table_->selectionModel()->selectedIndexes();
    return selection.size() == 1 ? &models_[selection.first().row()] : nullptr;
}

ModelWeightSelection ProjectModelBrowser::selected_weights() const {
    ModelWeightSelection result;
    for (const QModelIndex& index : table_->selectionModel()->selectedIndexes()) {
        if (!index.column() && multiple_selected()) {
            return {};
        }
        const QModelIndex cell = index.column() ? index : index.sibling(index.row(), 1);
        const QString weight = cell.data(Qt::UserRole).toString();
        if (!weight.isEmpty()) {
            result.emplace_back(index.sibling(index.row(), 0).data(Qt::UserRole).toString(), weight);
        }
    }
    return result;
}

void ProjectModelBrowser::set_current_model_id(const QString& id) {
    set_current_weight(id, jocelin::config::WeightType::LibTorch);
}

void ProjectModelBrowser::set_current_weight(const QString& id, jocelin::config::WeightType format,
                                             const QString& weight_id) {
    for (int row = 0; row < table_->topLevelItemCount(); ++row) {
        QTreeWidgetItem* item = table_->topLevelItem(row);
        if (item->data(0, Qt::UserRole).toString() != id) {
            continue;
        }
        const int column = weight_id.isEmpty() ? 0 : column_for_weight_format(format);
        if (column) {
            const int pos = item->data(column, Branches).toStringList().indexOf(weight_id);
            if (pos < 0) {
                return;
            }
            item->setData(column, Qt::UserRole, weight_id);
            item->setText(column, item->data(column, Labels).toStringList().at(pos));
        }
        select_range(table_->model()->index(row, column), Qt::NoModifier, false);
        table_->scrollToItem(item);
        return;
    }
    clear_selection();
}

void ProjectModelBrowser::clear_selection() {
    anchor_ = QModelIndex{};
    table_->selectionModel()->clear();
    table_->viewport()->update();
    update_actions();
}

void ProjectModelBrowser::set_management_multi_selection(bool enabled) {
    multi_ = enabled;
}

void ProjectModelBrowser::set_management_actions_enabled(bool enabled) {
    management_actions_enabled_ = enabled;
    for (QToolButton* button : findChildren<QToolButton*>(QString{}, Qt::FindDirectChildrenOnly)) {
        if (button != details_) {
            button->setVisible(enabled && button->defaultAction()->isVisible());
        }
    }
    update_actions();
}

int ProjectModelBrowser::column_for_weight_format(jocelin::config::WeightType format) {
    switch (format) {
    case jocelin::config::WeightType::LibTorch: return 1;
    case jocelin::config::WeightType::Onnx: return 2;
    case jocelin::config::WeightType::OpenVino: return 3;
    case jocelin::config::WeightType::TensorRt: return 4;
    }
    return 1;
}

QString ProjectModelBrowser::precision_label(jocelin::model::WeightPrecision precision) {
    switch (precision) {
    case jocelin::model::WeightPrecision::Float32: return QStringLiteral("FP32");
    case jocelin::model::WeightPrecision::Float16: return QStringLiteral("FP16");
    case jocelin::model::WeightPrecision::Int8: return QStringLiteral("INT8");
    }
    return QStringLiteral("—");
}

void ProjectModelBrowser::update_actions() {
    const auto* model = current_model();
    const QModelIndexList selection = table_->selectionModel()->selectedIndexes();
    const bool single_row = model && row_selected();
    bool removable = !selection.empty();
    bool has_weights = false;
    for (const QModelIndex& index : selection) {
        const auto& entry = models_[index.row()];
        removable &= entry.training_status != jocelin::model::ModelTrainingStatus::Running;
        has_weights |= !entry.weights.empty();
    }
    count_->setText(grid_text("%1 models").arg(models_.size()));
    selected_count_->setText(selection.empty() ? QString{} :
        (row_selected() ? grid_text("%1 models selected") : grid_text("%1 weights selected")).arg(selection.size()));
    import_->setEnabled(management_actions_enabled_);
    rename_->setEnabled(management_actions_enabled_ && single_row);
    convert_->setEnabled(management_actions_enabled_ && single_row && removable);
    export_->setEnabled(management_actions_enabled_ && has_weights);
    delete_->setEnabled(management_actions_enabled_ && removable);
    details_->setEnabled(model != nullptr);

}

} // namespace studio
