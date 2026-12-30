#pragma once

#include "common/ui/ui_metrics.h"
#include <QLabel>
#include <QVariant>

namespace studio::training_ui {

inline QLabel* field_label(const QString& text, QWidget* parent) {
    QLabel* label = new QLabel(text, parent);
    label->setProperty("configFieldLabel", true);
    return label;
}

inline void compact_control(QWidget* control) {
    control->setProperty("compact", true);
    control->setFixedHeight(UiMetrics::for_widget(control).control_height);
}

} // namespace studio::training_ui
