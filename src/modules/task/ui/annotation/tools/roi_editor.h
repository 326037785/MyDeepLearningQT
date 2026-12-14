#pragma once

#include <QObject>
#include <QSize>
#include <QImage>
#include <functional>
#include <string>

class QButtonGroup;
class QComboBox;
class QHBoxLayout;
class QToolButton;
class QPushButton;

namespace studio {
class RoiCanvas;
struct TaskDatasetBinding;
struct TaskSampleBinding;

class RoiEditor final : public QObject {
public:
    RoiEditor(QWidget* canvas, std::function<QRectF()> target, QHBoxLayout* tools,
              QHBoxLayout* layers, QButtonGroup* group = nullptr);
    void set_sample(const std::string& id, QSize size);
    std::function<TaskDatasetBinding*()> binding;
    std::function<void()> committed;
    QToolButton* tool;
    void remove();

private:
    TaskSampleBinding* current() const;
    void reload();
    void finish_edit();
    void refresh_actions();
    void apply_all();
    RoiCanvas* overlay_;
    QComboBox* inputs_;
    QPushButton* apply_;
    QPushButton* all_;
    QPushButton* cancel_;
    std::string id_;
    QSize size_;
    QImage alternate_;
    int index_ = 0;
};
} // namespace studio
