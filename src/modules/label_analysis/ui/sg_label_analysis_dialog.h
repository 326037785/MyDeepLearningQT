#pragma once
#include "modules/label_analysis/application/sg_analysis_execution.h"
#include "modules/workflow/model/workflow.h"
#include <QDialog>

class QCloseEvent;
class QLabel;
class QProgressBar;
class QPushButton;
class QTableWidget;

namespace studio {
class SgLabelAnalysisDialog final : public QDialog {
public:
    explicit SgLabelAnalysisDialog(const TaskDatasetBinding& binding, QWidget* parent = nullptr);
    void reject() override;

protected:
    void closeEvent(QCloseEvent* event) override;

private:
    void clear_results();
    void show_outcome();

    TaskDatasetBinding binding_;
    SgAnalysisOutcome outcome_;
    bool running_ = false;
    QLabel* status_ = nullptr;
    QLabel* summary_hint_ = nullptr;
    QProgressBar* progress_ = nullptr;
    QPushButton* analyze_button_ = nullptr;
    QTableWidget* summary_table_ = nullptr;
};
}
