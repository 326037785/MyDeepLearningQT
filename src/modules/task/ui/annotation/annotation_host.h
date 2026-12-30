#pragma once

#include "modules/task/ui/annotation/annotation_editor.h"

#include <common/model/model_list.h>
#include <QWidget>

class QComboBox;

namespace studio {

class ProjectModelBrowser;
struct SampleFilterState;

class AnnotationHost final : public QWidget {
public:
    explicit AnnotationHost(QWidget* parent);
    void bind(TaskWorkspaceService& service, SampleFilterState& filter);
    void clear();
    bool available() const { return editor_.widget != nullptr; }
    bool allow_without_samples() const { return spec_ && spec_->allow_without_samples; }
    SampleBrowser* browser() const { return editor_.browser; }
    void refresh_samples();
    void refresh_prediction();
    void set_models(const std::vector<jocelin::model::ModelEntry>& models);
    void synchronize_selection();
    bool confirm_transition();
    void clear_draft();
    void open_sample(const QString& id, const QStringList& scope, const std::function<void()>& activate);

    std::function<void()> changed;
    std::function<void()> reload;
    std::function<void()> prediction_changed;
    std::function<void(const QString&)> status;

private:
    void connect_classes(QListWidget* list);
    void build_models_tab();
    std::string add_annotation_class(const QString& name);
    std::string choose_annotation_class();

    TaskWorkspaceService* service_ = nullptr;
    const TaskAnnotationSpec* spec_ = nullptr;
    AnnotationEditor editor_;
    ProjectModelBrowser* models_ = nullptr;
    QComboBox* weight_branch_ = nullptr;
};

} // namespace studio
