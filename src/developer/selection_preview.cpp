#include "developer/selection_preview.h"

#include "common/ui/ui_metrics.h"

#include <QAbstractItemView>
#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QFile>
#include <QFontMetrics>
#include <QFormLayout>
#include <QFrame>
#include <QImage>
#include <QImageReader>
#include <QLabel>
#include <QRadioButton>
#include <QScrollArea>
#include <QSplitter>
#include <QTabWidget>
#include <QVBoxLayout>

#include <algorithm>

namespace studio {
namespace {

QLabel* description(const QString& text, QWidget* parent) {
    QLabel* label = new QLabel(text, parent);
    label->setProperty("meta", true);
    label->setWordWrap(true);
    label->setTextInteractionFlags(Qt::TextSelectableByMouse);
    label->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    return label;
}

QComboBox* choice(QWidget* parent, bool sizing_example, bool compact = false) {
    QComboBox* combo = new QComboBox(parent);
    combo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    combo->setMinimumContentsLength(14);
    combo->setMaxVisibleItems(8);
    combo->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    combo->addItems({"Short option", "Long option — inspect the complete value without changing the window width",
        QString::fromUtf8("中文长选项：表面缺陷检测、低置信度样本与批量推理结果筛选")});
    for (int index = 4; index <= 32; ++index) {
        combo->addItem(QString("Option %1 — scroll and select with the keyboard").arg(index));
    }
    if (sizing_example) {
        if (compact) {
            combo->setProperty("compact", true);
        }
        const UiMetricSet metrics = UiMetrics::for_widget(combo);
        combo->setMinimumHeight(compact ? std::max(24, metrics.compact_control_height) : std::max(30, metrics.control_height + 4));

    }
    return combo;
}

void mark_sizing_example(QAbstractButton* button, bool sizing_example) {
    if (sizing_example) {
        button->setMinimumHeight(std::max(30, UiMetrics::for_widget(button).control_height + 4));
    }
}

QWidget* comparison_column(QWidget* parent, bool sizing_example) {
    QFrame* panel = new QFrame(parent);
    panel->setProperty("sectionPanel", true);
    QVBoxLayout* root = new QVBoxLayout(panel);
    root->setContentsMargins(ThemeTokens::Space3, ThemeTokens::Space3, ThemeTokens::Space3, ThemeTokens::Space3);
    root->setSpacing(ThemeTokens::Space3);
    QLabel* title = new QLabel(sizing_example ? "Sizing examples / 尺寸示例" : "Shared theme / 公共主题", panel);
    title->setProperty("sectionTitle", true);
    root->addWidget(title);
    root->addWidget(description(sizing_example
        ? "Shared selection.qss; standard and compact sizing."
        : "Production selection controls. Same options and initial states.", panel));

    QFormLayout* form = new QFormLayout;
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    form->setSpacing(ThemeTokens::Space2);
    QComboBox* normal = choice(panel, sizing_example);
    normal->setAccessibleName(sizing_example ? "Sizing example standard choice" : "Shared theme standard choice");
    form->addRow("Standard", normal);
    QComboBox* compact = choice(panel, sizing_example, true);
    compact->setAccessibleName(sizing_example ? "Sizing example compact choice" : "Shared theme compact choice");
    compact->setCurrentIndex(1);
    form->addRow("Compact / long", compact);
    QComboBox* disabled = choice(panel, sizing_example);
    disabled->setCurrentIndex(2);
    disabled->setEnabled(false);
    disabled->setAccessibleName(sizing_example ? "Sizing example disabled choice" : "Shared theme disabled choice");
    form->addRow("Disabled", disabled);
    root->addLayout(form);
    QLabel* full = description("Selected: " + normal->currentText(), panel);
    full->setMinimumHeight(full->fontMetrics().lineSpacing() * 3);
    full->setAccessibleName("Full option text");
    root->addWidget(full);
    for (QComboBox* combo : {normal, compact}) {
        QObject::connect(combo, &QComboBox::currentTextChanged, full, [full](const QString& text) {
            full->setText("Selected: " + text);
        });
        QObject::connect(combo, qOverload<int>(&QComboBox::highlighted), full, [combo, full](int index) {
            full->setText("Highlighted: " + combo->itemText(index));
        });
    }

    QLabel* check_title = new QLabel("Checkbox states", panel);
    check_title->setProperty("sectionTitle", true);
    root->addWidget(check_title);
    const QStringList check_names = {"Unchecked — click the label", "Checked", "Partially checked",
        "Disabled unchecked", "Disabled checked", "Disabled partially checked"};
    for (int index = 0; index < check_names.size(); ++index) {
        QCheckBox* check = new QCheckBox(check_names[index], panel);
        if (index % 3 == 2) {
            check->setTristate(true);
            check->setCheckState(Qt::PartiallyChecked);
        } else {
            check->setChecked(index % 3 == 1);
        }
        check->setEnabled(index < 3);
        mark_sizing_example(check, sizing_example);
        root->addWidget(check);
    }

    QLabel* radio_title = new QLabel("Radio states", panel);
    radio_title->setProperty("sectionTitle", true);
    root->addWidget(radio_title);
    QButtonGroup* enabled_group = new QButtonGroup(panel);
    QButtonGroup* disabled_group = new QButtonGroup(panel);
    const QStringList radio_names = {"Selected option", "Alternative option", "Disabled selected", "Disabled unselected"};
    for (int index = 0; index < radio_names.size(); ++index) {
        QRadioButton* radio = new QRadioButton(radio_names[index], panel);
        (index < 2 ? enabled_group : disabled_group)->addButton(radio);
        radio->setChecked(index % 2 == 0);
        radio->setEnabled(index < 2);
        mark_sizing_example(radio, sizing_example);
        root->addWidget(radio);
    }
    root->addStretch();
    return panel;
}

} // namespace

void add_selection_preview_tab(QTabWidget* tabs) {
    QScrollArea* scroll = new QScrollArea(tabs);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    QWidget* body = new QWidget(scroll);
    QVBoxLayout* root = new QVBoxLayout(body);
    root->setContentsMargins(ThemeTokens::Space3, ThemeTokens::Space3, ThemeTokens::Space3, ThemeTokens::Space3);
    root->setSpacing(ThemeTokens::Space3);
    root->addWidget(description(
        "Selection states / 选择控件状态 — shared production theme. "
        "Hover or press Tab/Space to inspect states. Open a list and use arrows, Enter and Esc. "
        "Hover an option or press Alt+I for its full text; the readout also follows keyboard highlighting. "
        "There are 32 options for scrolling. Resize the columns or move this window near a screen edge before opening the popup.", body));
    QFile file(":/studio/styles/selection.qss");
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        root->addWidget(new QLabel("Cannot load shared selection stylesheet: " + file.errorString(), body));
    } else {
        QSplitter* split = new QSplitter(Qt::Horizontal, body);
        split->setChildrenCollapsible(false);
        split->addWidget(comparison_column(split, false));
        // QSS image URLs use image-format plugins, unlike IconProvider's direct
        // QSvgRenderer path. Missing deployment must not look like an unchecked state.
        QStringList missing_glyphs;
        for (const char* resource : {":/studio/icons/down.svg", ":/studio/controls/chevron-disabled.svg",
                                    ":/studio/controls/check.svg", ":/studio/controls/mixed.svg",
                                    ":/studio/controls/radio-dot.svg"}) {
            QImageReader reader(QString::fromLatin1(resource));
            if (reader.read().isNull()) {
                missing_glyphs.append(QString::fromLatin1(resource) + ": " + reader.errorString());
            }
        }
        if (missing_glyphs.isEmpty()) {
            split->addWidget(comparison_column(split, true));
        } else {
            QLabel* unavailable = description(
                "State examples unavailable: cannot decode required state markers. "
                "Check the deployed imageformats/qsvg.dll and Qt5Svg.dll.\n\n" + missing_glyphs.join('\n'), split);
            unavailable->setProperty("inlineWarning", true);
            split->addWidget(unavailable);
        }
        split->setStretchFactor(0, 1);
        split->setStretchFactor(1, 1);
        root->addWidget(split, 1);
    }
    scroll->setWidget(body);
    tabs->addTab(scroll, "Selection states");
}

} // namespace studio
