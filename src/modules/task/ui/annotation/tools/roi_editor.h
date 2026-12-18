#pragma once

#include <QObject>
#include <QSize>
#include <QImage>
#include <functional>
#include <string>

class QCheckBox;
class QDoubleSpinBox;
class QButtonGroup;
class QComboBox;
class QHBoxLayout;
class QToolButton;
class QPushButton;

namespace studio {
class SampleBrowser;
enum class RoiApplyScope;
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
    void set_browser(SampleBrowser* browser);
    void refresh_actions();

private:
    TaskSampleBinding* current() const;
    void reload();
    void finish_edit();
    void apply_batch(RoiApplyScope scope);
    QWidget* separator_;
    QCheckBox* auto_match_;
    QPushButton* forward_;
    QPushButton* specific_;
    QDoubleSpinBox* max_error_;
    SampleBrowser* browser_ = nullptr;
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
