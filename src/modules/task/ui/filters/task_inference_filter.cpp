#include "modules/task/ui/filters/task_inference_filter.h"

#include "modules/task/ui/filters/cls_inference_filter.h"
#include "modules/task/ui/filters/od_inference_filter.h"
#include "modules/task/ui/filters/sg_inference_filter.h"

#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <common/config/ai_config.h>

namespace studio {
namespace {

class AdInferenceFilterContent final : public InferenceFilterContent {
public:
    AdInferenceFilterContent() : InferenceFilterContent(nullptr) {
        auto* form = new QFormLayout(this);
        strategy_->addItems({tr("Max"), tr("Top 1% mean"), tr("Integral")});
        threshold_->setDecimals(8);
        threshold_->setRange(-1e10, 1e10);
        threshold_->setSingleStep(0.01);
        form->addRow(tr("Image score"), strategy_);
        form->addRow(tr("NG threshold"), threshold_);
    }

    void load(const jocelin::config::AiConfig& config) override {
        strategy_->setCurrentIndex(int(config.ad_score));
        threshold_->setValue(config.anomaly_threshold);
    }

    bool apply_to(jocelin::config::AiConfig& config, QString&) const override {
        config.ad_score = static_cast<jocelin::config::AdScore>(strategy_->currentIndex());
        config.anomaly_threshold = threshold_->value();
        return true;
    }
private:
    QComboBox* strategy_ = new QComboBox(this);
    QDoubleSpinBox* threshold_ = new QDoubleSpinBox(this);
};

// Task composition lives here so the workspace and panel remain Task-independent.
const TaskInferenceFilterSpec filter_specs[] = {
    {"ad", []() -> std::unique_ptr<InferenceFilterContent> { return std::make_unique<AdInferenceFilterContent>(); }},
    {"sg", []() -> std::unique_ptr<InferenceFilterContent> {
        return std::make_unique<SgInferenceFilterContent>();
    }},
    {"cls", []() -> std::unique_ptr<InferenceFilterContent> {
        return std::make_unique<ClsInferenceFilterContent>();
    }},
    {"od", []() -> std::unique_ptr<InferenceFilterContent> {
        return std::make_unique<OdInferenceFilterContent>();
    }},
};

} // namespace

const TaskInferenceFilterSpec* find_inference_filter_spec(const std::string& task) {
    for (const TaskInferenceFilterSpec& spec : filter_specs) {
        if (task == spec.task) {
            return &spec;
        }
    }
    return nullptr;
}

} // namespace studio
