#pragma once

#include "modules/task/ui/samples/sample_filter.h"

#include <QWidget>

#include <functional>
#include <string>
#include <vector>

class QLabel;
class QSpinBox;
class QTableWidget;

namespace studio {

class SampleBrowser;
class TaskWorkspaceService;

class DatasetSplitView final : public QWidget {
public:
    explicit DatasetSplitView(QWidget* parent = nullptr);
    SampleFilterState* filter_state = nullptr;
    void set_service(TaskWorkspaceService* service);
    void refresh();
    void apply_smart_split();
    std::function<void()> changed;
    std::function<void(const QString&)> status;

private:
    void refresh_assignments(bool split_only = true);
    void refresh_stats();
    std::vector<std::string> visible_sample_ids() const;
    TaskWorkspaceService* service_ = nullptr;
    SampleBrowser* thumbnails_ = nullptr;
    QTableWidget* table_ = nullptr;
    QSpinBox* train_percent_ = nullptr;
    QSpinBox* validation_percent_ = nullptr;
    QSpinBox* test_percent_ = nullptr;
    QSpinBox* seed_ = nullptr;
    QLabel* train_value_ = nullptr;
    QLabel* validation_value_ = nullptr;
    QLabel* test_value_ = nullptr;
    QLabel* warning_ = nullptr;
    bool rebuilding_ = false;
};

} // namespace studio
