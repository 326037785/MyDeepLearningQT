#pragma once

#include <QFrame>
#include <functional>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QScrollArea;
class QSpinBox;

namespace studio {

class TaskWorkspaceService;
class TrainingInputEditor;

class TrainingSettingsPanel final : public QFrame {
public:
    explicit TrainingSettingsPanel(QWidget* parent);
    void refresh(TaskWorkspaceService* service);
    void set_locked(bool locked);
    QPushButton* start() const { return start_; }
    std::function<void()> changed;

private:
    void commit_model_spec();
    void populate_model_options();
    void update_advanced_presentation();
    void update_training_content_height();
    TaskWorkspaceService* service_ = nullptr;
    bool rebuilding_ = false;
    bool locked_ = false;
    QPushButton* start_ = nullptr;
    QComboBox* model_index_ = nullptr;
    QComboBox* model_scale_ = nullptr;
    TrainingInputEditor* input_ = nullptr;
    QSpinBox* batch_size_ = nullptr;
    QSpinBox* epochs_ = nullptr;
    QSpinBox* save_interval_ = nullptr;
    QDoubleSpinBox* learning_rate_ = nullptr;
    QCheckBox* use_gpu_ = nullptr;
    QLineEdit* output_directory_ = nullptr;
    QSpinBox* workers_ = nullptr;
    QDoubleSpinBox* weight_decay_ = nullptr;
    QComboBox* optimizer_ = nullptr;
    QComboBox* scheduler_ = nullptr;
    QPushButton* augmentation_button_ = nullptr;
    QPushButton* advanced_toggle_ = nullptr;
    QFrame* advanced_panel_ = nullptr;
    QScrollArea* workspace_scroll_ = nullptr;
    QWidget* settings_panel_ = nullptr;
};

} // namespace studio
