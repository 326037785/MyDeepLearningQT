#pragma once
#include "modules/label_analysis/application/sg_analysis_execution.h"
#include "modules/label_analysis/application/sg_analysis_statistics.h"
#include "modules/workflow/model/workflow.h"
#include <QDialog>

class QCloseEvent;
class QComboBox;
class QSpinBox;
class QLabel;
class QProgressBar;
class QPushButton;
class QTableWidget;

namespace studio {
class SgFeatureHistogramPlot;
class SgFeatureScatterPlot;
class SgRegionGallery;
class SgLabelAnalysisDialog final : public QDialog {
public:
    explicit SgLabelAnalysisDialog(const TaskDatasetBinding& binding, QWidget* parent = nullptr);
    void reject() override;

protected:
    bool event(QEvent* event) override;
    void closeEvent(QCloseEvent* event) override;

private:
    void clear_results();
    void show_outcome();
    void update_statistics();
    void update_separation();
    void update_distribution();
    void update_outliers();
    void refresh_analysis_tabs();
    void update_scatter();
    void inspect_region(size_t index);
    QString class_label(int class_id) const;

    TaskDatasetBinding binding_;
    SgAnalysisOutcome outcome_;
    bool running_ = false;
    QLabel* status_ = nullptr;
    QLabel* summary_hint_ = nullptr;
    QProgressBar* progress_ = nullptr;
    QPushButton* analyze_button_ = nullptr;
    QTableWidget* summary_table_ = nullptr;
    QTableWidget* separation_table_ = nullptr;
    QTableWidget* distribution_table_ = nullptr;
    QTableWidget* outlier_table_ = nullptr;
    QComboBox* stats_feature_ = nullptr;
    QComboBox* separation_feature_ = nullptr;
    QComboBox* distribution_feature_ = nullptr;
    QComboBox* distribution_class_ = nullptr;
    QComboBox* outlier_feature_ = nullptr;
    QComboBox* outlier_class_ = nullptr;
    QComboBox* outlier_method_ = nullptr;
    QComboBox* outlier_group_ = nullptr;
    QComboBox* scatter_x_ = nullptr;
    QComboBox* scatter_y_ = nullptr;
    QLabel* scatter_hint_ = nullptr;
    QLabel* distribution_summary_ = nullptr;
    SgRegionGallery* gallery_ = nullptr;
    SgFeatureScatterPlot* scatter_plot_ = nullptr;
    QSpinBox* distribution_bins_ = nullptr;
    QLabel* separation_hint_ = nullptr;
    QLabel* distribution_hint_ = nullptr;
    QLabel* outlier_hint_ = nullptr;
    SgFeatureHistogramPlot* distribution_plot_ = nullptr;
    std::vector<SgAnalysisGroup> active_groups_;
    std::set<int> active_classes_;
};
}
