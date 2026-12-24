#pragma once

#include "modules/task/ui/samples/sample_filter.h"

#include <common/model/model_list.h>
#include <QString>
#include <QStringList>
#include <QVariant>
#include <QWidget>

#include <functional>
#include <optional>
#include <vector>

class QComboBox;
class QDoubleSpinBox;
class QFrame;
class QGridLayout;
class QLabel;
class QPushButton;
class QTableWidget;

namespace studio {

class SampleFilter;
class TaskWorkspaceService;

struct InferenceResultSet;

class ResultsWorkspace final : public QWidget {
public:
    explicit ResultsWorkspace(QWidget* parent = nullptr);
    SampleFilterState* filter_state = nullptr;
    std::function<void(const QString&, const QStringList&)> open_annotation_requested;
    void set_service(TaskWorkspaceService* service);
    void set_models(const std::vector<jocelin::model::ModelEntry>& models);
    void set_active(bool active);
    void refresh();
    void export_results();

private:
    struct Column {
        QString key;
        QString title;
        bool numeric = false;
    };
    struct RowData {
        size_t result_index = 0;
        QString split;
        bool included = false;
        QString sample_id;
        QString image_path;
        bool openable = false;
        QStringList cells;
        QVector<QVariant> sort_values;
        QString tooltip;
        int order = 0;
    };
    struct PerformanceCard {
        QString key;
        QLabel* value = nullptr;
    };

    const InferenceResultSet* selected_result_set() const;
    void bind_sample_filter();
    void rebuild_selectors();
    void rebuild_performance_cards(const QString& task);
    void configure_table(const QString& task);
    void refresh_performance();
    void refresh_table();
    std::vector<RowData> collect_rows(bool filtered) const;
    void sort_rows();
    void update_empty_state();
    void set_performance_value(const QString& key, const QString& text);

    TaskWorkspaceService* service_ = nullptr;
    TaskWorkspaceService* bound_filter_service_ = nullptr;
    SampleFilterState* bound_filter_state_ = nullptr;
    bool rebuilding_ = false;
    bool active_ = true;
    bool dirty_ = true;
    QString configured_task_;
    QString configured_table_task_;

    QComboBox* model_combo_ = nullptr;
    QComboBox* weight_combo_ = nullptr;
    QPushButton* open_folder_ = nullptr;
    QPushButton* export_button_ = nullptr;

    QWidget* content_ = nullptr;
    QFrame* performance_panel_ = nullptr;
    QComboBox* performance_scope_ = nullptr;
    QGridLayout* performance_layout_ = nullptr;
    QVector<PerformanceCard> performance_cards_;
    QLabel* state_ = nullptr;
    QWidget* empty_state_ = nullptr;
    QWidget* empty_filler_ = nullptr;

    SampleFilter* sample_filter_ = nullptr;
    SampleFilterState local_filter_state_;
    QPushButton* metric_toggle_ = nullptr;
    QWidget* metric_rule_ = nullptr;
    QComboBox* metric_filter_ = nullptr;
    QComboBox* metric_condition_ = nullptr;
    QDoubleSpinBox* metric_value_ = nullptr;
    QTableWidget* table_ = nullptr;
    QLabel* selected_sample_ = nullptr;
    QPushButton* open_annotation_ = nullptr;

    QVector<Column> columns_;
    std::vector<RowData> rows_;
    int sort_column_ = -1;
    bool sort_descending_ = false;
};

} // namespace studio
