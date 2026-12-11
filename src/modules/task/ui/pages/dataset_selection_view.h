#pragma once

#include <QImage>
#include <QWidget>

#include <functional>

class QComboBox;
class QLabel;
class QLineEdit;
class QResizeEvent;
class QTableWidget;
class QToolButton;

namespace studio {

class TaskWorkspaceService;

struct DatasetConfig;
struct TaskDatasetBinding;

class DatasetSelectionView final : public QWidget {
public:
    explicit DatasetSelectionView(QWidget* parent = nullptr);
    void set_service(TaskWorkspaceService* service);
    void refresh();
    std::function<void()> changed;
    std::function<void(int node_id)> open_dataset_requested;
    std::function<bool(int, DatasetConfig, int, const TaskDatasetBinding*)> dataset_replace_requested;

protected:
    void resizeEvent(QResizeEvent* event) override;

private:
    void apply_filter();
    void refresh_bucket_preview(bool reload_image = true);
    TaskWorkspaceService* service_ = nullptr;
    QWidget* annotation_exchange_ = nullptr;
    QLineEdit* search_ = nullptr;
    QComboBox* filter_ = nullptr;
    QTableWidget* table_ = nullptr;
    QLabel* sample_value_ = nullptr;
    QLabel* image_value_ = nullptr;
    QLabel* selected_value_ = nullptr;
    QLabel* quality_value_ = nullptr;
    QLabel* issue_banner_ = nullptr;
    QLabel* preview_ = nullptr;
    QLabel* preview_position_ = nullptr;
    QLabel* preview_filename_ = nullptr;
    QToolButton* previous_image_ = nullptr;
    QToolButton* next_image_ = nullptr;
    QImage preview_image_;
    int preview_image_index_ = 0;
    bool rebuilding_ = false;
};

} // namespace studio
