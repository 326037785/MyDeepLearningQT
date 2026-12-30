#pragma once

#include "modules/task/ui/samples/sample_filter.h"

#include <QWidget>

#include <functional>

class QLabel;
class QSpinBox;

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
    TaskWorkspaceService* service_ = nullptr;
    SampleBrowser* thumbnails_ = nullptr;
    QString preview_path_;
    QSpinBox* train_percent_ = nullptr;
    QSpinBox* validation_percent_ = nullptr;
    QSpinBox* test_percent_ = nullptr;
    QSpinBox* seed_ = nullptr;
    QLabel* train_value_ = nullptr;
    QLabel* validation_value_ = nullptr;
    QLabel* test_value_ = nullptr;
    QLabel* warning_ = nullptr;
};

} // namespace studio
