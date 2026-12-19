#pragma once

#include <common/config/ai_config.h>
#include <common/config/augment_catalog.h>

#include <QDialog>

class QDoubleSpinBox;
class QTreeWidget;
class QTreeWidgetItem;
class QVariantAnimation;

namespace studio {

class AugmentationCanvas;
class AugmentationDialog final : public QDialog {
public:
    AugmentationDialog(jocelin::config::ToolType task,
                       const jocelin::config::Augment& current,
                       QWidget* parent = nullptr, const QString& sample = {});

    const jocelin::config::Augment& value() const { return draft_; }

private:
    void render_parameters(const std::string& operator_id);
    void apply();

    jocelin::config::ToolType task_;
    jocelin::config::Augment draft_;
    std::vector<jocelin::config::AugmentDescriptor> descriptors_;
    QDoubleSpinBox* probability_ = nullptr;
    QTreeWidget* operations_ = nullptr;
    QTreeWidgetItem* editor_ = nullptr;
    AugmentationCanvas* canvas_ = nullptr;
    QVariantAnimation* animation_ = nullptr;
    std::string selected_;
    void show_effect(double amount, int interval = 0);
    void demonstrate();
};

} // namespace studio
