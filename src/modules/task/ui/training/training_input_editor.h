#pragma once

#include <QObject>
#include <functional>

class QGridLayout;
class QSpinBox;
class QComboBox;
class QCheckBox;
class QLabel;

namespace studio {

struct TaskNodeConfig;

class TrainingInputEditor final : public QObject {
public:
    explicit TrainingInputEditor(QGridLayout* grid);
    void load(const TaskNodeConfig& task);
    void commit(TaskNodeConfig& task) const;
    void set_locked(bool locked);
    std::function<void()> changed;

private:
    void show_patch(bool patch);
    QSpinBox* image_width_ = nullptr;
    QSpinBox* image_height_ = nullptr;
    QLabel* image_size_separator_ = nullptr;
    QComboBox* image_size_preset_ = nullptr;
    QWidget* image_size_ = nullptr;
    QLabel* size_label_ = nullptr;
    QLabel* patch_size_label_ = nullptr;
    QLabel* step_size_label_ = nullptr;
    QWidget* patch_size_row_ = nullptr;
    QWidget* step_size_row_ = nullptr;
    QCheckBox* by_patch_ = nullptr;
    QSpinBox* patch_height_ = nullptr;
    QSpinBox* patch_width_ = nullptr;
    QSpinBox* step_height_ = nullptr;
    QSpinBox* step_width_ = nullptr;
};

} // namespace studio
