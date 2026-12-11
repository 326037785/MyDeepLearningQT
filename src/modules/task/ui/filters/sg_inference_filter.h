#pragma once

#include "modules/task/ui/filters/inference_filter_panel.h"

class QCheckBox;
class QGridLayout;
class QLineEdit;
class QSlider;
class QSpinBox;

namespace studio {

class SgInferenceFilterContent final : public InferenceFilterContent {
public:
    explicit SgInferenceFilterContent(QWidget* parent = nullptr);
    void load(const jocelin::config::AiConfig& config) override;
    bool apply_to(jocelin::config::AiConfig& config, QString& error) const override;
    // Patch inference always applies morphology. Locking forces the switch on and
    // disables it while radius and iterations stay editable; unlocking shows the Task's
    // saved whole-image preference again.
    void set_morphology_locked(bool locked);

private:
    void build_ui();
    void build_confidence_controls(QGridLayout* fields);
    void build_region_controls(QGridLayout* fields);
    void build_morphology_controls(QGridLayout* fields);
    void connect_controls();
    void show_morphology_state();

    QLineEdit* pixel_confidence_ = nullptr;
    QLineEdit* region_confidence_ = nullptr;
    QSlider* pixel_slider_ = nullptr;
    QSlider* region_slider_ = nullptr;
    QSpinBox* min_area_ = nullptr;
    QLineEdit* max_area_ = nullptr;
    QLineEdit* min_aspect_ = nullptr;
    QLineEdit* max_aspect_ = nullptr;
    QCheckBox* morphology_ = nullptr;
    QSpinBox* iterations_ = nullptr;
    QSpinBox* radius_ = nullptr;
    bool morphology_locked_ = false;
    // Task preference shown while unlocked. apply_to() is const and still records
    // what an unlocked Apply wrote.
    mutable bool saved_morphological_refine_ = true;
};

} // namespace studio
