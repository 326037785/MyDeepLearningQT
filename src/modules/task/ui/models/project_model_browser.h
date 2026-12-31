#pragma once

#include "modules/task/application/model_weight_selection.h"

#include <common/model/model_list.h>
#include <QStringList>
#include <QWidget>

#include <functional>
#include <QItemSelectionModel>
#include <utility>
#include <vector>

class QAction;
class QModelIndex;
class QLabel;
class QMenu;
class QToolButton;
class QTreeWidget;
class QTreeWidgetItem;

namespace studio {

class TaskWorkspaceService;
class ModelDetailWindow;

class ProjectModelBrowser final : public QWidget {
public:
    explicit ProjectModelBrowser(QWidget* parent = nullptr);

    void set_models(const std::vector<jocelin::model::ModelEntry>& models);

    const std::vector<jocelin::model::ModelEntry>& models() const { return models_; }

    QString current_model_id() const;

    const jocelin::model::ModelEntry* current_model() const;

    void set_current_model_id(const QString& id);

    void clear_selection();

    bool multiple_selected() const;
    bool row_selected() const;
    ModelWeightSelection selected_weights() const;
    void set_management_multi_selection(bool enabled);

    void set_management_actions_enabled(bool enabled);

    void set_detail_service(const TaskWorkspaceService* service);
    void refresh_training_metric();

    void set_training_mode() { model_for_training_ = true; }

    void set_current_weight(
        const QString& model_id,
        jocelin::config::WeightType format,
        const QString& weight_id = {});

    std::function<void(const QString&)> selection_changed;
    std::function<void(const QString&, const QString&)> weight_branch_selection_changed;
    std::function<void(const QString&, const QString&, jocelin::config::WeightType)> convert_weight_requested;
    std::function<void()> selection_updated;
    std::function<void()> import_requested;
    std::function<void(const ModelWeightSelection&)> export_requested;
    std::function<void(const QString&)> rename_requested;
    std::function<void(const QStringList&)> delete_models_requested;
    std::function<void(const ModelWeightSelection&)> delete_model_weights_requested;
    std::function<void(const QString&, const QString&)> delete_model_weight_requested;
    std::function<void()> clear_models_requested;

private:
    void selection_updated_by_user();
    void select_all_models();
    void fit_columns();
    void choose_branch(const QModelIndex& index);
    void select_range(const QModelIndex& index, Qt::KeyboardModifiers modifiers, bool dragging);
    bool eventFilter(QObject* watched, QEvent* event) override;

    static int column_for_weight_format(jocelin::config::WeightType format);

    static QString precision_label(jocelin::model::WeightPrecision precision);

    void open_details();
    void populate_details(ModelDetailWindow* popup, const jocelin::model::ModelEntry* model);
    void refresh_details();
    void update_actions();

    QTreeWidget* table_ = nullptr;
    const TaskWorkspaceService* detail_service_ = nullptr;
    QToolButton* details_ = nullptr;
    QList<ModelDetailWindow*> detail_windows_;
    QLabel* count_ = nullptr;
    QLabel* selected_count_ = nullptr;
    QToolButton* convert_button_ = nullptr;
    QAction* convert_ = nullptr;
    QMenu* management_menu_ = nullptr;
    QAction* import_ = nullptr;
    QAction* export_ = nullptr;
    QAction* rename_ = nullptr;
    QAction* delete_ = nullptr;
    std::vector<jocelin::model::ModelEntry> models_;
    QPersistentModelIndex anchor_;
    QItemSelection before_drag_;
    bool dragging_ = false;
    bool multi_ = false;
    bool model_for_training_ = false;
    bool management_actions_enabled_ = true;
};

} // namespace studio
