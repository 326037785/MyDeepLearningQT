#include "modules/task/ui/annotation/annotation_editor.h"
#include "modules/task/ui/annotation/editors/class_assignment_panel.h"
#include "modules/task/ui/annotation/shared/annotation_panels.h"
#include "modules/task/application/task_workspace_service.h"
#include "modules/task/presentation/inference_preview_index.h"
#include "modules/task/presentation/sample_presentation.h"
#include "modules/task/ui/results/image_result_canvas.h"
#include "modules/task/ui/samples/sample_browser.h"

#include <QCheckBox>
#include <QComboBox>
#include <QIcon>
#include <QMenu>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSplitter>
#include <QTabWidget>
#include <QVBoxLayout>

namespace studio {

AnnotationEditor create_anomaly_editor(QWidget* parent, const AnnotationContext& context) {
    auto* service = &context.service;
    auto* splitter = new QSplitter(Qt::Horizontal, parent);
    splitter->setChildrenCollapsible(false);
    auto* list = new QWidget(splitter);
    auto* column = new QVBoxLayout(list);
    auto* browser = new SampleBrowser(list);
    column->addWidget(browser->filter());
    column->addWidget(browser, 1);
    browser->split_requested = context.assign_split;

    auto* view = new QWidget(splitter);
    auto* layout = new QVBoxLayout(view);
    auto* bar = new QHBoxLayout;
    auto* images = new QComboBox(view);
    auto* annotation = new QCheckBox(QObject::tr("Annotations"), view);
    auto* prediction = new QCheckBox(QObject::tr("Prediction"), view);
    auto* heatmap = new QCheckBox(QObject::tr("Heatmap"), view);
    prediction->setChecked(true);
    bar->addWidget(annotation);
    bar->addWidget(prediction);
    bar->addWidget(heatmap);
    bar->addStretch();
    bar->addWidget(images);
    layout->addLayout(bar);
    auto* canvas = new ImageResultCanvas(view);
    layout->addWidget(canvas, 1);
    canvas->set_annotation_visible(false);
    QObject::connect(annotation, &QCheckBox::toggled, canvas, &ImageResultCanvas::set_annotation_visible);
    QObject::connect(prediction, &QCheckBox::toggled, canvas, &ImageResultCanvas::set_prediction_visible);
    QObject::connect(heatmap, &QCheckBox::toggled, canvas, &ImageResultCanvas::set_heatmap_visible);

    auto* tabs = new QTabWidget(splitter);
    auto* panel = new ClassAssignmentPanel(tabs, QObject::tr("Choose a class, then assign it to the selected images."),
        {}, QObject::tr("Assign to selected images"), true);
    tabs->addTab(panel, QObject::tr("Classes"));
    for (const auto& label : service->binding().classes) {
        panel->classes->addItem(new QListWidgetItem(annotation_class_icon(QColor(QString::fromStdString(label.color))),
                                                   QString::fromStdString(label.name)));
    }
    splitter->setStretchFactor(1, 1);
    splitter->setSizes({260, 740, 260});

    const auto refresh_prediction = [service, browser, canvas, images] {
        const int index = browser->current_source_index();
        if (index < 0 || images->currentIndex() < 0) {
            canvas->clear();
            return;
        }
        const auto& binding = service->binding();
        const auto& sample = binding.samples.at(index);
        canvas->set_annotation_text(image_target_label(binding, sample));
        canvas->set_prediction(InferencePreviewIndex{}.lookup(*service, images->currentData().toString(),
                                                             browser->current_sample_id()));
    };
    const auto show_image = [canvas, images, refresh_prediction] {
        if (images->currentIndex() < 0 || !canvas->load(images->currentData().toString(), nullptr)) {
            canvas->clear();
            return;
        }
        refresh_prediction();
    };
    QObject::connect(images, qOverload<int>(&QComboBox::currentIndexChanged), canvas, show_image);
    browser->current_requested = [service, panel, images, show_image](int index, const QString&) {
        const QSignalBlocker blocker(images);
        images->clear();
        panel->setEnabled(index >= 0);
        if (index >= 0) {
            const auto& sample = service->binding().samples.at(index);
            panel->classes->setCurrentRow(sample.class_label);
            for (const auto& path : sample.image_paths) {
                images->addItem(QFileInfo(QString::fromStdString(path)).fileName(), QString::fromStdString(path));
            }
        }
        images->setVisible(images->count() > 1);
        show_image();
        return true;
    };
    const auto refresh_samples = [service, browser] {
        const auto& binding = service->binding();
        std::vector<SampleBrowserEntry> entries;
        for (int i = 0; service->source_node_id() != 0 && i < static_cast<int>(binding.samples.size()); ++i) {
            const auto& sample = binding.samples[i];
            if (!sample.selected || sample.image_paths.empty()) { continue; }
            const QString path = QString::fromStdString(sample.image_paths.front());
            entries.push_back({sample.sample_id, path, image_display_name(i, sample),
                               image_target_label(binding, sample), split_label(sample.split), path, i});
        }
        browser->set_entries(entries);
        browser->current_requested(browser->current_source_index(), browser->current_sample_id());
    };
    panel->assign_requested = [browser, service, refresh_samples, changed = context.changed](int label) {
        const auto ids = browser->selected_sample_ids();
        if (ids.empty()) { return; }
        const std::string id = label < 0 ? std::string{} : service->binding().classes.at(label).id;
        for (const auto& sample : ids) {
            service->set_class_for_sample(sample, id);
        }
        refresh_samples();
        changed();
    };
    browser->extend_context_menu = [panel, service](QMenu& menu, const std::vector<std::string>& ids) {
        int current_label = -1;
        if (ids.size() == 1) {
            for (const auto& sample : service->binding().samples) {
                if (sample.sample_id == ids.front()) {
                    current_label = sample.class_label;
                    break;
                }
            }
        }
        QMenu* class_menu = panel->append_class_actions(menu, current_label);
        class_menu->addSeparator();
        class_menu->addAction(panel->tr("Clear annotation"), panel, [panel] { panel->assign_requested(-1); });
    };
    canvas->setContextMenuPolicy(Qt::CustomContextMenu);
    QObject::connect(canvas, &QWidget::customContextMenuRequested, browser, [browser, canvas](const QPoint& position) {
        const auto ids = browser->selected_sample_ids();
        if (ids.empty()) { return; }
        QMenu menu(canvas);
        browser->append_context_actions(menu, ids);
        menu.exec(canvas->mapToGlobal(position));
    });
    AnnotationEditor editor;
    editor.widget = splitter;
    editor.inspector = tabs;
    editor.browser = browser;
    editor.refresh_samples = refresh_samples;
    editor.refresh_prediction = refresh_prediction;
    return editor;
}

} // namespace studio
