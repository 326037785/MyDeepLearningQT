#pragma once

#include <QObject>
#include <QSize>
#include <QImage>
#include <functional>
#include <string>

class QAction;
class QVBoxLayout;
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
class AnnularPreview;
struct TaskDatasetBinding;
struct TaskSampleBinding;

class RoiEditor final : public QObject {
public:
    RoiEditor(QWidget* canvas, std::function<QRectF()> target, QHBoxLayout* tools,
              QHBoxLayout* layers, QButtonGroup* group = nullptr, bool annular_supported = false);
    void set_sample(const std::string& id, QSize size);
    std::function<TaskDatasetBinding*()> binding;
    std::function<void()> committed;
    void install_preview(QVBoxLayout* layout, std::function<QImage()> source,
                         std::function<QImage()> overlay, std::function<double()> opacity);
    void refresh_preview();
    QToolButton* tool;
    void remove();
    void set_browser(SampleBrowser* browser);
    void refresh_actions();

private:
    TaskSampleBinding* current() const;
    bool annular_selected() const;
    void reload();
    void finish_edit();
    void apply_batch(RoiApplyScope scope);
    AnnularPreview* strip_ = nullptr;
    QAction* rectangle_action_ = nullptr;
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
    QPushButton* preview_;
    QAction* annular_action_ = nullptr;
    std::string id_;
    QSize size_;
    QImage alternate_;
    int index_ = 0;
};
} // namespace studio
