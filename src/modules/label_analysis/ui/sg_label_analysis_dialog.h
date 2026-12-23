#pragma once
#include <QDialog>
#include "modules/workflow/model/workflow.h"

namespace studio {
class SgLabelAnalysisDialog final : public QDialog {
public:
    explicit SgLabelAnalysisDialog(const TaskDatasetBinding& binding, QWidget* parent = nullptr);
};
}
