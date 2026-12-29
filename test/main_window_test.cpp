#include "app/main_window.h"
#include "modules/task/ui/pages/dataset_selection_view.h"
#include "modules/task/ui/pages/inference_workspace.h"
#include "modules/task/ui/task_workspace.h"
#include "modules/task/ui/annotation/sg/segmentation_annotation.h"
#include "modules/task/ui/results/image_result_canvas.h"
#include "modules/task/ui/image/image_viewport_transform.h"
#include "modules/project/application/project_manager.h"
#include "modules/project/storage/project_storage.h"
#include "modules/workflow/ui/node_workspace.h"
#include <torch/serialize.h>
#include "modules/workflow/ui/workflow_scene.h"
#include <common/exception/pipeline_exception.h>
#include <algorithm>
#include <array>
#include <functional>
#include <iostream>

#include <QAction>
#include <QAbstractItemView>
#include <QApplication>
#include <QtCore/qtestsupport_core.h>
#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QDialog>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QMessageBox>
#include <QMenu>
#include <QGraphicsView>
#include <QImage>
#include <QInputDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QDialogButtonBox>
#include <QListWidget>
#include <QMouseEvent>
#include <QPushButton>
#include <QSettings>
#include <QSpinBox>
#include <QStackedWidget>
#include <QStyle>
#include <QStyleOptionViewItem>
#include <QTableWidget>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QTimer>
#include <QToolButton>
#include <QTreeWidget>

namespace {

studio::NodeItem* node(studio::WorkflowScene* scene, int node_id) {
    for (auto* item : scene->items()) {
        auto* candidate = dynamic_cast<studio::NodeItem*>(item);
        if (candidate && candidate->data(0).toInt() == node_id) return candidate;
    }
    return nullptr;
}

void dataset_lifecycle_ui() {
    const auto require = [](bool value, const char* message) { if (!value) throw std::runtime_error(message); };
    QTemporaryDir fixtures;
    QImage input(8, 6, QImage::Format_RGB888); input.fill(Qt::red);
    const auto a = fixtures.filePath("a.png"), b = fixtures.filePath("b.png");
    require(input.save(a) && input.save(b), "cannot create lifecycle UI inputs");
    studio::MainWindow window;
    auto* view = window.findChild<QGraphicsView*>("workflowView");
    auto* scene = dynamic_cast<studio::WorkflowScene*>(view->scene());
    auto* workspace = window.findChild<studio::NodeWorkspace*>("nodeWorkspace");
    auto& graph = *scene->model();
    const int source = graph.add_node(studio::NodeKind::DatasetInput);
    std::get<studio::DatasetConfig>(graph.node(source).config).items = {{a.toStdString(), {}, true, "sample"}};
    const int owner = graph.add_task_node({"cls"}), peer = graph.add_task_node({"cls"}), detached = graph.add_task_node({"cls"});
    for (int id : {owner, peer, detached}) {
        graph.connect(source, 0, id, 0);
        auto& task = std::get<studio::TaskNodeConfig>(graph.node(id).config);
        task.dataset_binding.classes = {{"cat", "cat", "#112233", true, false}};
        task.dataset_binding.samples.front().class_label = 0;
        task.dataset_binding.samples.front().annotation_state = "annotated";
        task.runtime.results.resize(1);
    }
    graph.remove_connection({source, 0, detached, 0});
    scene->rebuild();
    bool accept = false;
    int confirmations = 0;
    QString error;
    QTimer dialogs;
    QObject::connect(&dialogs, &QTimer::timeout, [&] {
        if (auto* message = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
            if (message->windowTitle() == "Delete / replace Dataset") {
                ++confirmations;
                if (!message->text().contains("#" + QString::number(owner)) ||
                    message->text().contains("#" + QString::number(detached))) error = "confirmation included detached Task";
                message->button(accept ? QMessageBox::Yes : QMessageBox::Cancel)->click();
            } else { error = message->text(); message->accept(); }
        }
    });
    dialogs.start(10);
    studio::DatasetConfig replacement;
    replacement.items = {{b.toStdString(), {}, true, "new"}};
    require(!workspace->dataset_replace_requested(source, replacement, 0, nullptr) && confirmations == 1 &&
        std::get<studio::TaskNodeConfig>(graph.node(owner).config).runtime.results.size() == 1 &&
        std::get<studio::DatasetConfig>(graph.node(source).config).items.front().path == a.toStdString(),
        "cancelled replacement changed state");
    node(scene, source)->setSelected(true);
    scene->delete_selected_items();
    require(confirmations == 2 && graph.nodes().count(source) == 1 && graph.connections().size() == 2,
        "cancelled DataNode deletion changed topology");
    accept = true;
    require(workspace->dataset_replace_requested(source, replacement, 0, nullptr) && error.isEmpty(),
        "confirmed Dataset replacement failed");
    for (int id : {owner, peer}) {
        const auto& task = std::get<studio::TaskNodeConfig>(graph.node(id).config);
        require(task.dataset_binding.samples.front().sample_id == "new" && task.runtime.results.empty() &&
            task.dataset_binding.samples.front().annotation_state == "unannotated" && task.dataset_binding.classes.front().id == "cat",
            "replacement failed to clear all connected Tasks or lost classes");
    }
    node(scene, source)->setSelected(true);
    scene->delete_selected_items();
    require(error.isEmpty() && graph.nodes().count(source) == 0 && graph.connections().empty() &&
        std::get<studio::TaskNodeConfig>(graph.node(owner).config).dataset_binding.samples.empty() &&
        std::get<studio::TaskNodeConfig>(graph.node(detached).config).dataset_binding.samples.front().class_label == 0 &&
        std::get<studio::TaskNodeConfig>(graph.node(detached).config).runtime.results.size() == 1,
        "confirmed DataNode deletion damaged detached Task or retained connected annotations");
    dialogs.stop();
}

} // namespace

int main(int argc, char** argv) try {
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    QApplication application(argc, argv);
    QTemporaryDir settings_directory;
    if (!settings_directory.isValid()) return 1;
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settings_directory.path());
    dataset_lifecycle_ui();
    QTemporaryDir temporary;
    if (!temporary.isValid()) return 1;
    QDir root(temporary.path());
    root.mkpath("dataset");
    QImage sample(96, 72, QImage::Format_RGB888);
    sample.fill(QColor("#C65B32"));
    const QString sample_path = root.filePath("dataset/sample.png");
    if (!sample.save(sample_path)) return 2;

    studio::MainWindow window;
    window.resize(1440, 900);
    auto* view = window.findChild<QGraphicsView*>("workflowView");
    auto* scene = view ? dynamic_cast<studio::WorkflowScene*>(view->scene()) : nullptr;
    auto* run = window.findChild<QAction*>("openTaskAction");
    if (!scene || !run || run->isEnabled()) return 3;
    auto* save = window.findChild<QAction*>("saveProjectAction");
    auto* save_as = window.findChild<QAction*>("saveProjectAsAction");
    if (!save || !save_as || save->shortcut() != QKeySequence::Save ||
        save_as->shortcut() != QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_S))
        return 40;
    if (!window.findChild<QPushButton*>("addDatasetButton") ||
        !window.findChild<QPushButton*>("addTask_sgButton") ||
        !window.findChild<QPushButton*>("addTask_clsButton")) return 4;

    if (!scene->model()) return 47;
    if (!scene->model()->nodes().empty()) return 48;

    window.findChild<QPushButton*>("addDatasetButton")->click();
    window.findChild<QPushButton*>("addTask_sgButton")->click();
    application.processEvents();
    auto* dataset = node(scene, 1);
    auto* task = node(scene, 2);
    if (!dataset || !task) return 6;
    const auto& created_task = std::get<studio::TaskNodeConfig>(scene->model()->node(2).config);
    if (created_task.task != "sg" || !scene->model()->connections().empty())
        return 42;
    auto* property_batch = window.findChild<QSpinBox*>("propertiesTrainingBatchSize");
    if (!property_batch) return 43;
    property_batch->setValue(17);
    if (std::get<studio::TaskNodeConfig>(scene->model()->node(2).config)
            .training.batch_size != 17)
        return 44;
    scene->begin_connection_drag(
        dataset->port(studio::PortDirection::Output, 0),
        dataset->port(studio::PortDirection::Output, 0)->scenePos());
    scene->finish_connection_drag(
        dataset->port(studio::PortDirection::Output, 0),
        task->port(studio::PortDirection::Input, 0)->scenePos());

    scene->node_activated(1);
    application.processEvents();
    auto* import = window.findChild<QPushButton*>("datasetImportButton");
    if (!import) return 7;
    bool imported = false;
    QTimer::singleShot(0, [&imported, sample_path] {
        auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if (!dialog) return;
        auto* path = dialog->findChild<QLineEdit*>("datasetImportPathEdit");
        auto* add = dialog->findChild<QPushButton*>("datasetAddPathButton");
        auto* buttons = dialog->findChild<QDialogButtonBox*>();
        QPushButton* apply = buttons ? buttons->button(QDialogButtonBox::Save) : nullptr;
        if (!path || !add || !apply) {
            dialog->reject();
            return;
        }
        path->setText(sample_path);
        add->click();
        if (!QTest::qWaitFor([apply] { return apply->isEnabled(); })) {
            dialog->reject();
            return;
        }
        apply->click();
        imported = true;
    });
    import->click();
    if (!imported) return 8;
    window.findChild<QPushButton*>("nodeWorkspaceBackButton")->click();

    scene->node_activated(2);
    application.processEvents();
    auto* pages = window.findChild<QStackedWidget*>("taskStepPages");
    if (!pages) return 10;
    for (int step = 1; step <= 6; ++step) {
        auto* button = window.findChild<QPushButton*>(
            QString("workspaceStep%1Button").arg(step));
        if (!button || !button->isEnabled()) return 11;
    }
    auto* data_table = window.findChild<QTableWidget*>("taskDataTable");
    auto* search = window.findChild<QLineEdit*>("taskDataSearch");
    if (!data_table || data_table->rowCount() != 1 || !search) return 12;
    if (!data_table->item(0, 1)->text().startsWith("img_00001.png") ||
        !data_table->item(0, 1)->toolTip().contains("Original name: sample.png"))
        return 25;
    QLabel* data_preview = window.findChild<QLabel*>("taskDataPreview");
    QLabel* data_position = window.findChild<QLabel*>("taskDataImagePosition");
    QLabel* data_filename = window.findChild<QLabel*>("taskDataImageFilename");
    QToolButton* previous_image = window.findChild<QToolButton*>("taskDataPreviousImage");
    QToolButton* next_image = window.findChild<QToolButton*>("taskDataNextImage");
    if (!data_preview || !data_position || !data_filename || !previous_image || !next_image ||
        !QTest::qWaitFor([data_preview] {
            return !data_preview->pixmap(Qt::ReturnByValue).isNull();
        }) || data_position->text() != "1 / 1" ||
        data_filename->text() != "sample.png" || previous_image->isEnabled() || next_image->isEnabled()) {
        return 120;
    }
    data_table->item(0, 0)->setCheckState(Qt::Unchecked);
    if (std::get<studio::TaskNodeConfig>(scene->model()->node(2).config)
            .dataset_binding.samples.front().selected ||
        data_table->currentRow() != 0 || data_filename->text() != "sample.png") {
        return 121;
    }
    data_table->item(0, 0)->setCheckState(Qt::Checked);
    search->setText("no-such-sample");
    application.processEvents();
    if (!data_table->isRowHidden(0) || data_position->text() != "0 / 0") {
        return 122;
    }
    search->setText("sample");
    application.processEvents();
    if (data_table->isRowHidden(0)) return 13;

    window.findChild<QPushButton*>("workspaceStep2Button")->click();
    application.processEvents();
    studio::MaskCanvas* canvas = window.findChild<studio::MaskCanvas*>("segmentationMaskCanvas");
    QListWidget* classes = window.findChild<QListWidget*>("segmentationClassList");
    QToolButton* add_class = window.findChild<QToolButton*>("segmentationAddClassButton");
    auto* pan = window.findChild<QToolButton*>("segmentationPanButton");
    auto* transform_region = window.findChild<QToolButton*>(
        "segmentationTransformRegionButton");
    auto* brush = window.findChild<QToolButton*>("segmentationBrushButton");
    auto* eraser = window.findChild<QToolButton*>("segmentationEraserButton");
    auto* rectangle = window.findChild<QToolButton*>("segmentationRectangleButton");
    auto* polygon = window.findChild<QToolButton*>("segmentationPolygonButton");
    auto* fill = window.findChild<QToolButton*>("segmentationFillButton");
    auto* pick = window.findChild<QToolButton*>("segmentationPickButton");
    if (!canvas || !classes || !add_class || !pan || !transform_region || !brush || !eraser ||
        !rectangle || !polygon || !fill || !pick) return 15;
    if (!add_class->text().isEmpty()) {
        return 16;
    }
    for (QToolButton* tool : {add_class, pan, transform_region, brush, eraser, rectangle, polygon, fill, pick}) {
        if (tool->icon().isNull() || tool->accessibleName().isEmpty() ||
            tool->toolTip().isEmpty() || tool->toolTip().contains('\n')) return 16;
    }
    auto* data_page = dynamic_cast<studio::DatasetSelectionView*>(pages->widget(0));
    if (!data_page || !data_page->changed) return 70;
    auto& task_config = std::get<studio::TaskNodeConfig>(scene->model()->node(2).config);
    task_config.dataset_binding.classes.push_back({"imported-class", "imported", "#1F8A9E", true, false});
    data_page->changed();
    window.findChild<QPushButton*>("workspaceStep1Button")->click();
    window.findChild<QPushButton*>("workspaceStep2Button")->click();
    application.processEvents();
    if (classes->count() != 2 || classes->item(1)->text() != "imported" ||
        classes->currentRow() != 0)
        return 71;
    task_config.dataset_binding.classes.resize(1);
    window.findChild<QPushButton*>("workspaceStep1Button")->click();
    data_page->changed();
    window.findChild<QPushButton*>("workspaceStep2Button")->click();
    application.processEvents();
    if (classes->count() != 1 || window.findChild<QComboBox*>("segmentationClassCombo")) {
        return 72;
    }

    window.move(0, 0);
    window.show();
    application.processEvents();

    const QPoint center = canvas->rect().center();
    const auto pointer = [canvas](QEvent::Type type, const QPoint& point) {
        QMouseEvent event(type, point, Qt::LeftButton,
            type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(canvas, &event);
    };
    // Drive the real Board on release. The timer also closes an unexpected prompt on press.
    const auto draw = [&](const QPoint& point,
                          std::function<void(QDialog&)> handle_board = {}) {
        bool released = false;
        bool completed_before_prompt = true;
        QTimer dialogs;
        QObject::connect(&dialogs, &QTimer::timeout, [&] {
            QDialog* board = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!board) {
                return;
            }
            if (!released || !handle_board || board->objectName() != "annotationClassBoard") {
                completed_before_prompt = false;
                board->reject();
                return;
            }
            handle_board(*board);
        });
        dialogs.start(0);
        pointer(QEvent::MouseButtonPress, point);
        QApplication::processEvents();
        released = true;
        pointer(QEvent::MouseButtonRelease, point);
        return completed_before_prompt;
    };
    const auto enter_name = [](const QString& name) {
        QTimer::singleShot(0, [name] {
            if (QInputDialog* dialog = qobject_cast<QInputDialog*>(QApplication::activeModalWidget())) {
                dialog->setTextValue(name);
                dialog->accept();
            }
        });
    };
    auto& binding = task_config.dataset_binding;
    const QImage empty_canvas = canvas->mask_image();
    brush->click();
    bool cancelled = false;
    if (!draw(center, [&](QDialog& board) {
            if (QLineEdit* name = board.findChild<QLineEdit*>("annotationNewClassName")) {
                name->setText("cancelled");
                cancelled = true;
            }
            board.reject();
        }) || !cancelled || binding.classes.size() != 1 || canvas->mask_image() != empty_canvas ||
        canvas->is_dirty() || canvas->can_undo() || !binding.samples.front().regions.empty()) {
        return 92;
    }
    if (!draw(center, [](QDialog& board) {
            QLineEdit* name = board.findChild<QLineEdit*>("annotationNewClassName");
            QDialogButtonBox* buttons = board.findChild<QDialogButtonBox*>();
            if (!name || !buttons) {
                board.reject();
                return;
            }
            name->setText("foreground");
            buttons->button(QDialogButtonBox::Ok)->click();
        }) || binding.classes.size() != 2 || !canvas->is_dirty() || !canvas->can_undo() ||
        !binding.samples.front().regions.empty() || classes->currentRow() != 0) {
        return 93;
    }
    const auto click_class_color = [](QListWidget* list, int row, const QColor& color, bool accept) {
        QApplication::processEvents();
        QListWidgetItem* item = list->item(row);
        if (!item) {
            return false;
        }
        QStyleOptionViewItem option;
        option.initFrom(list);
        option.rect = list->visualItemRect(item);
        option.decorationSize = list->iconSize();
        option.features = QStyleOptionViewItem::HasDecoration | QStyleOptionViewItem::HasDisplay;
        option.text = item->text();
        if (item->flags().testFlag(Qt::ItemIsUserCheckable)) {
            option.features |= QStyleOptionViewItem::HasCheckIndicator;
            option.checkState = item->checkState();
        }
        const QPoint point = list->style()->subElementRect(
            QStyle::SE_ItemViewItemDecoration, &option, list).center();
        QApplication::processEvents();
        bool opened = false;
        QTimer timer;
        QObject::connect(&timer, &QTimer::timeout, [&] {
            QColorDialog* dialog = qobject_cast<QColorDialog*>(QApplication::activeModalWidget());
            if (!dialog) {
                return;
            }
            opened = true;
            if (accept) {
                dialog->setCurrentColor(color);
                dialog->accept();
            } else {
                dialog->reject();
            }
        });
        timer.start(0);
        QMouseEvent press(QEvent::MouseButtonPress, point, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(list->viewport(), &press);
        QMouseEvent release(QEvent::MouseButtonRelease, point, Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
        QApplication::sendEvent(list->viewport(), &release);
        timer.stop();
        return opened;
    };
    const auto click_class_part = [](QListWidget* list, int row, QStyle::SubElement part,
                                     bool double_click = false) {
        QListWidgetItem* item = list->item(row);
        if (!item) {
            return false;
        }
        QStyleOptionViewItem option;
        option.initFrom(list);
        option.rect = list->visualItemRect(item);
        option.decorationSize = list->iconSize();
        option.features = QStyleOptionViewItem::HasDecoration | QStyleOptionViewItem::HasDisplay;
        option.text = item->text();
        if (item->flags().testFlag(Qt::ItemIsUserCheckable)) {
            option.features |= QStyleOptionViewItem::HasCheckIndicator;
            option.checkState = item->checkState();
        }
        const QPoint point = list->style()->subElementRect(part, &option, list).center();
        QApplication::processEvents();
        bool unexpected_dialog = false;
        QTimer timer;
        QObject::connect(&timer, &QTimer::timeout, [&] {
            if (QDialog* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget())) {
                unexpected_dialog = true;
                dialog->reject();
            }
        });
        timer.start(0);
        QMouseEvent press(double_click ? QEvent::MouseButtonDblClick : QEvent::MouseButtonPress,
                          point, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(list->viewport(), &press);
        QMouseEvent release(QEvent::MouseButtonRelease, point, Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
        QApplication::sendEvent(list->viewport(), &release);
        timer.stop();
        QApplication::processEvents();
        return !unexpected_dialog;
    };
    QTabWidget* sg_inspector = window.findChild<QTabWidget*>("segmentationAnnotationInspector");
    if (!sg_inspector) {
        throw std::runtime_error("SG class inspector missing");
    }
    sg_inspector->setCurrentIndex(0);
    application.processEvents();
    const bool sg_color_opened = click_class_color(classes, 1, QColor("#6A52C8"), true);
    const std::string sg_color_selected = binding.classes[1].color;
    const bool sg_cancel_opened = click_class_color(classes, 1, QColor("#112233"), false);
    if (!sg_color_opened || sg_color_selected != "#6a52c8" || !sg_cancel_opened ||
        binding.classes[1].color != "#6a52c8" || classes->currentRow() != 1) {
        std::cerr << "color dialogs: " << sg_color_opened << ", " << sg_cancel_opened
                  << "; colors: " << sg_color_selected << ", " << binding.classes[1].color << '\n';
        throw std::runtime_error("SG class color selection or cancellation failed");
    }
    classes->setCurrentRow(0);
    const QImage painted = canvas->mask_image();
    canvas->undo();
    if (painted == empty_canvas || canvas->mask_image() != empty_canvas || !canvas->can_redo()) {
        return 94;
    }
    canvas->redo();
    QToolButton* save_mask = window.findChild<QToolButton*>("segmentationSaveMaskButton");
    QToolButton* rename_class = window.findChild<QToolButton*>("segmentationRenameClassButton");
    QToolButton* delete_class = window.findChild<QToolButton*>("segmentationDeleteClassButton");
    QToolButton* lock_class = window.findChild<QToolButton*>("segmentationLockClassButton");
    QToolButton* move_up = window.findChild<QToolButton*>("segmentationMoveClassUpButton");
    if (!save_mask || !rename_class || !delete_class || !lock_class || !move_up ||
        canvas->mask_image() != painted) {
        return 95;
    }
    save_mask->click();
    if (binding.samples.front().annotation_state != "annotated" || canvas->is_dirty()) {
        return 96;
    }
    const std::string foreground_id = binding.classes[1].id;
    enter_name("road");
    add_class->click();
    if (binding.classes.size() != 3 || classes->currentRow() != 0) {
        return 97;
    }
    if (!click_class_part(classes, 1, QStyle::SE_ItemViewItemText) || classes->currentRow() != 1 ||
        !click_class_part(classes, 1, QStyle::SE_ItemViewItemText) || classes->currentRow() != 0) {
        throw std::runtime_error("clicking the selected class did not clear the selection");
    }
    if (!click_class_part(classes, 1, QStyle::SE_ItemViewItemText) || classes->currentRow() != 1 ||
        !click_class_part(classes, 1, QStyle::SE_ItemViewItemText, true) || classes->currentRow() != 0) {
        throw std::runtime_error("rapid clicks did not clear the class selection");
    }
    classes->setCurrentRow(1);
    if (!click_class_part(classes, 1, QStyle::SE_ItemViewItemText) || classes->currentRow() != 0 ||
        !click_class_part(classes, 1, QStyle::SE_ItemViewItemText) || classes->currentRow() != 1 ||
        !click_class_part(classes, 2, QStyle::SE_ItemViewItemText) || classes->currentRow() != 2) {
        throw std::runtime_error("programmatic selection or switching classes failed");
    }
    if (!click_class_part(classes, 2, QStyle::SE_ItemViewItemCheckIndicator) ||
        classes->currentRow() != 2 || binding.classes.back().visible ||
        !click_class_part(classes, 2, QStyle::SE_ItemViewItemCheckIndicator) ||
        classes->currentRow() != 2 || !binding.classes.back().visible) {
        throw std::runtime_error("class visibility click changed the selection");
    }
    const std::string road_id = binding.classes.back().id;
    move_up->click();
    enter_name("lane");
    rename_class->click();
    lock_class->click();
    if (!binding.classes[1].locked || !lock_class->isChecked() ||
        binding.classes[1].id != road_id || binding.classes[1].name != "lane" ||
        binding.samples.front().regions.front().vRun.front().label != 2) {
        return 98;
    }
    classes->currentItem()->setCheckState(Qt::Unchecked);
    if (binding.classes[1].visible) {
        return 99;
    }
    lock_class->click();
    classes->currentItem()->setCheckState(Qt::Checked);
    const int stroke_spacing = std::min(canvas->width(), canvas->height() * 4 / 3) / 3;
    if (!draw(center + QPoint(stroke_spacing, 0)) || !canvas->is_dirty()) {
        return 100;
    }
    if (!click_class_part(classes, 1, QStyle::SE_ItemViewItemText) || classes->currentRow() != 0) {
        throw std::runtime_error("selected class could not be cleared before drawing");
    }
    bool assigned_existing = false;
    if (!draw(center - QPoint(stroke_spacing, 0), [&road_id, &assigned_existing](QDialog& board) {
            QComboBox* existing = board.findChild<QComboBox*>("annotationExistingClass");
            QToolButton* add_from_board = board.findChild<QToolButton*>("annotationAddClassButton");
            QLineEdit* name = board.findChild<QLineEdit*>("annotationNewClassName");
            QDialogButtonBox* buttons = board.findChild<QDialogButtonBox*>();
            if (!existing || !add_from_board || !name || !buttons ||
                add_from_board->icon().isNull() || !add_from_board->text().isEmpty() ||
                existing->count() != 2 || !existing->isVisible() || name->isVisible()) {
                board.reject();
                return;
            }
            const int index = existing->findData(QString::fromStdString(road_id));
            if (index < 0) {
                board.reject();
                return;
            }
            existing->setCurrentIndex(index);
            QPushButton* confirm = buttons->button(QDialogButtonBox::Ok);
            add_from_board->click();
            if (!name->isVisible() || confirm->isEnabled()) {
                board.reject();
                return;
            }
            name->setText("unused");
            add_from_board->click();
            if (!existing->isVisible() || existing->currentIndex() != index || !confirm->isEnabled()) {
                board.reject();
                return;
            }
            assigned_existing = true;
            confirm->click();
        }) || !assigned_existing || binding.classes.size() != 3 || classes->currentRow() != 0) {
        return 101;
    }
    // Only the draft references lane. Its deletion is immediate and undo cannot restore it.
    classes->setCurrentRow(1);
    delete_class->click();
    canvas->undo();
    canvas->redo();
    if (binding.classes.size() != 2 || binding.classes[1].id != foreground_id ||
        canvas->mask_image() != painted ||
        canvas->is_dirty()) {
        throw std::runtime_error("unexpected canvas after deleting a draft-only class: count=" +
            std::to_string(binding.classes.size()) + " mask_equal=" +
            std::to_string(canvas->mask_image() == painted) + " dirty=" +
            std::to_string(canvas->is_dirty()));
    }
    classes->setCurrentRow(1);
    const auto confirm_delete = [&](QMessageBox::StandardButton response) {
        QTimer::singleShot(0, [response] {
            if (QMessageBox* dialog = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
                dialog->button(response)->click();
            }
        });
        delete_class->click();
    };
    confirm_delete(QMessageBox::Cancel);
    if (binding.classes.size() != 2 || binding.samples.front().regions.empty()) {
        return 103;
    }
    confirm_delete(QMessageBox::Yes);
    if (binding.classes.size() != 1 || !binding.samples.front().regions.empty() ||
        binding.samples.front().annotation_state != "unannotated" ||
        canvas->mask_image() != empty_canvas || canvas->is_dirty() || classes->currentRow() != 0) {
        return 104;
    }

    window.findChild<QPushButton*>("workspaceStep3Button")->click();
    application.processEvents();
    auto* split_table = window.findChild<QTableWidget*>("taskSplitTable");
    if (!split_table || split_table->rowCount() != 1)
        return 20;
    if (!split_table->item(0, 0)->text().startsWith("img_00001.png") ||
        !split_table->item(0, 0)->toolTip().contains("Original name: sample.png"))
        return 26;
    split_table->editItem(split_table->item(0, 3));
    auto* assignment = qobject_cast<QComboBox*>(split_table->cellWidget(0, 3));
    if (!assignment) return 21;
    assignment->setCurrentIndex(assignment->findData("train"));
    Q_EMIT assignment->activated(assignment->currentIndex());
    window.findChild<QPushButton*>("applySmartSplitButton")->click();

    window.findChild<QPushButton*>("workspaceStep4Button")->click();
    application.processEvents();
    if (!window.findChild<QSpinBox*>("trainingBatchSize") ||
        !window.findChild<QSpinBox*>("trainingEpochs") ||
        !window.findChild<QLineEdit*>("trainingOutputDirectory") ||
        !window.findChild<QWidget*>("embeddedTrainingMonitor") ||
        !window.findChild<QWidget*>("trainingProjectModelBrowser") ||
        !window.findChild<QPushButton*>("trainingRunDetailsButton")) return 22;
    auto* loss_chart = window.findChild<QWidget*>("embeddedLossChart");
    auto* training_start =
        window.findChild<QPushButton*>("trainingStartButton");
    auto* stop_training =
        window.findChild<QPushButton*>("trainingStopButton");
    auto* pause_training =
        window.findChild<QPushButton*>("trainingPauseButton");
    auto* resume_training =
        window.findChild<QPushButton*>("trainingResumeButton");
    if (!loss_chart || !training_start || !stop_training ||
        !pause_training || !resume_training)
        return 29;
    auto* advanced_toggle =
        window.findChild<QPushButton*>("trainingAdvancedToggle");
    auto* advanced_panel =
        window.findChild<QWidget*>("trainingAdvancedPanel");
    if (!advanced_toggle || !advanced_panel) return 73;
    advanced_toggle->click();
    application.processEvents();
    if (!advanced_panel->isVisible()) return 74;
    advanced_toggle->click();

    // SG patch training replaces the whole-image size in place and keeps both
    // modes' values.
    auto* by_patch = window.findChild<QCheckBox*>("trainingByPatch");
    auto* whole_image_row = window.findChild<QWidget*>("trainingImageSizeRow");
    auto* patch_size_row = window.findChild<QWidget*>("trainingPatchSizeRow");
    auto* step_size_row = window.findChild<QWidget*>("trainingStepSizeRow");
    auto* patch_height = window.findChild<QSpinBox*>("trainingPatchHeight");
    auto* patch_width = window.findChild<QSpinBox*>("trainingPatchWidth");
    auto* step_height = window.findChild<QSpinBox*>("trainingStepHeight");
    auto* step_width = window.findChild<QSpinBox*>("trainingStepWidth");
    if (!by_patch || by_patch->isHidden() || !whole_image_row || !patch_size_row ||
        !step_size_row || !patch_height || !patch_width || !step_height || !step_width ||
        whole_image_row->isHidden() || !patch_size_row->isHidden() || !step_size_row->isHidden()) {
        return 105;
    }
    patch_height->setValue(128);
    patch_width->setValue(256);
    step_height->setValue(64);
    step_width->setValue(128);
    by_patch->click();
    application.processEvents();
    if (!task_config.training.by_patch ||
        task_config.training.patch_size != std::array<int, 2>{128, 256} ||
        task_config.training.step_size != std::array<int, 2>{64, 128} ||
        patch_size_row->isHidden() || step_size_row->isHidden() ||
        !whole_image_row->isHidden()) {
        return 106;
    }
    by_patch->click();
    application.processEvents();
    if (task_config.training.by_patch || !patch_size_row->isHidden() ||
        whole_image_row->isHidden() ||
        task_config.training.patch_size != std::array<int, 2>{128, 256} ||
        task_config.training.image_width == 128) {
        return 107;
    }

    window.findChild<QPushButton*>("workspaceStep5Button")->click();
    application.processEvents();
    auto* inference_images = window.findChild<QListWidget*>("inferenceImageList");
    auto* inference_device_type =
        window.findChild<QComboBox*>("inferenceDeviceType");
    auto* inference_device = window.findChild<QComboBox*>("inferenceDevice");
    auto* checked_weight = window.findChild<QLabel*>("inferenceCheckedWeight");
    if (!window.findChild<QWidget*>("inferenceProjectModelBrowser") ||
        !inference_images ||
        !inference_device_type || !inference_device ||
        !checked_weight || checked_weight->text().isEmpty() ||
        !window.findChild<QSpinBox*>("inferenceBatchSize")) return 23;
    if (inference_device_type->findText("CPU") < 0 ||
        inference_device_type->currentText() != "CPU" ||
        inference_device->count() < 1)
        return 90;

    const auto model_rows = [](QWidget& workspace, const char* name) {
        QWidget* browser = workspace.findChild<QWidget*>(name);
        return browser ? browser->findChild<QTreeWidget*>("projectModelBrowserList") : nullptr;
    };
    const auto branch_check = [](QTreeWidget* rows, int column) {
        QWidget* cell = rows && rows->topLevelItemCount() > 0
            ? rows->itemWidget(rows->topLevelItem(0), column) : nullptr;
        return cell ? cell->findChild<QCheckBox*>("projectModelWeightDeleteCheckBox") : nullptr;
    };

    const auto create_weight_file = [&root](const QString& name) {
        QFile file(root.filePath(name));
        return file.open(QIODevice::WriteOnly) && file.write("route-test") > 0;
    };
    if (!create_weight_file("route.pt") ||
        !create_weight_file("route.onnx") ||
        !create_weight_file("route.xml") ||
        !create_weight_file("route.engine"))
        return 91;
    studio::ProjectModel route_model;
    route_model.id = "route_model";
    route_model.name = "Route model";
    route_model.task = jocelin::config::ToolType::Sg;
    route_model.model_scale = jocelin::config::ModelScale::S;
    const auto add_route_weight = [&](const std::string& id,
                                      jocelin::config::WeightType format,
                                      const QString& path) {
        jocelin::model::ModelWeight weight;
        weight.id = id;
        weight.format = format;
        if (format == jocelin::config::WeightType::Onnx) {
            weight.normalization.emplace();
        }
        weight.role = format == jocelin::config::WeightType::LibTorch
            ? jocelin::model::WeightRole::Training
            : jocelin::model::WeightRole::Inference;
        weight.path = path.toStdString();
        weight.supported_device_types =
            jocelin::model::default_supported_devices(format);
        route_model.weights.push_back(std::move(weight));
    };
    add_route_weight("libtorch_fp32", jocelin::config::WeightType::LibTorch,
                     root.filePath("route.pt"));
    add_route_weight("onnx_fp32", jocelin::config::WeightType::Onnx,
                     root.filePath("route.onnx"));
    add_route_weight("openvino_fp32", jocelin::config::WeightType::OpenVino,
                     root.filePath("route.xml"));
    add_route_weight("tensorrt_fp16", jocelin::config::WeightType::TensorRt,
                     root.filePath("route.engine"));
    studio::TaskWorkspaceService route_service(*scene->model(), 2);
    route_service.add_class("foreground");
    route_model.classes = route_service.training_classes();
    studio::InferenceWorkspace route_workspace;
    route_workspace.set_service(&route_service);
    route_service.task().model_list.restore({route_model}, 2);
    route_workspace.set_models({route_model});
    QLineEdit* pixel = route_workspace.findChild<QLineEdit*>("sgFilterPixelConfidence");
    QPushButton* apply_filter = route_workspace.findChild<QPushButton*>("inferenceFilterApply");
    QToolButton* filter_toggle = route_workspace.findChild<QToolButton*>("inferenceFilterToggle");
    if (!pixel || !apply_filter || !filter_toggle) {
        throw std::runtime_error("SG filter editor missing");
    }
    filter_toggle->click();
    int filter_changes = 0;
    route_workspace.changed = [&filter_changes] { ++filter_changes; };
    pixel->setText("0.625");
    apply_filter->click();
    if (filter_changes != 1 || route_service.task().inference_config.confidence_threshold != 0.625f) {
        throw std::runtime_error("SG filter did not apply to its TaskNode");
    }
    // All three model browsers follow their TaskNode, including same-type Nodes.
    studio::WorkflowGraph model_graph = *scene->model();
    const int second_model_node = model_graph.add_task_node({"sg"});
    model_graph.connect(1, 0, second_model_node, 0);
    studio::TaskWorkspaceService second_filter_service(model_graph, second_model_node);
    second_filter_service.task().inference_config.confidence_threshold = 0.25f;
    pixel->setText("0.8");
    route_workspace.set_service(&second_filter_service);
    pixel = route_workspace.findChild<QLineEdit*>("sgFilterPixelConfidence");
    if (!pixel || pixel->text().toDouble() != 0.25) {
        throw std::runtime_error("SG filter retained another Node's draft");
    }
    pixel->setText("0.375");
    apply_filter->click();
    if (second_filter_service.task().inference_config.confidence_threshold != 0.375f ||
        route_service.task().inference_config.confidence_threshold != 0.625f) {
        throw std::runtime_error("SG filter mixed TaskNode configurations");
    }
    const int classification_node = model_graph.add_task_node({"cls"});
    studio::TaskWorkspaceService classification_filter_service(model_graph, classification_node);
    route_workspace.set_service(&classification_filter_service);
    route_workspace.set_service(&route_service);
    pixel = route_workspace.findChild<QLineEdit*>("sgFilterPixelConfidence");
    if (!pixel || pixel->text().toDouble() != 0.625) {
        throw std::runtime_error("SG filter did not restore the owning Node's settings");
    }
    std::get<studio::TaskNodeConfig>(model_graph.node(2).config).model_list.restore({route_model}, 2);
    auto independent_model = route_model;
    independent_model.name = "Independent Node model";
    std::get<studio::TaskNodeConfig>(model_graph.node(second_model_node).config).model_list.restore({independent_model}, 2);
    studio::TaskWorkspace owned_workspace;
    model_graph.connect(1, 0, classification_node, 0);
    studio::TaskNodeConfig& color_classification =
        std::get<studio::TaskNodeConfig>(model_graph.node(classification_node).config);
    color_classification.dataset_binding.classes = {{"color-class", "cat", "#193c66", true, false}};
    color_classification.dataset_binding.samples = binding.samples;
    color_classification.dataset_binding.samples.front().class_label = 0;
    color_classification.dataset_binding.samples.front().annotation_state = "annotated";
    owned_workspace.resize(1200, 800);
    owned_workspace.move(0, 0);
    owned_workspace.bind(&model_graph, classification_node);
    owned_workspace.show();
    owned_workspace.activate_step(studio::TaskWorkspace::Step::Annotation);
    application.processEvents();
    QListWidget* classification_classes = owned_workspace.findChild<QListWidget*>("classificationClassList");
    QTabWidget* classification_inspector = owned_workspace.findChild<QTabWidget*>("classificationAnnotationInspector");
    // Only SG offers patch training.
    QCheckBox* classification_patch = owned_workspace.findChild<QCheckBox*>("trainingByPatch");
    if (!classification_patch || !classification_patch->isHidden()) {
        throw std::runtime_error("CL training page offered patch training");
    }
    if (classification_inspector) {
        classification_inspector->setCurrentIndex(0);
        application.processEvents();
    }
    if (!classification_classes || classification_classes->count() != 1 ||
        !click_class_color(classification_classes, 0, QColor("#CC7812"), true) ||
        color_classification.dataset_binding.classes.front().color != "#cc7812" ||
        classification_classes->currentRow() != 0) {
        throw std::runtime_error("CL class color selection failed");
    }
    if (!click_class_part(classification_classes, 0, QStyle::SE_ItemViewItemText) ||
        classification_classes->currentRow() != -1 ||
        color_classification.dataset_binding.samples.front().class_label != 0 ||
        !click_class_part(classification_classes, 0, QStyle::SE_ItemViewItemText) ||
        classification_classes->currentRow() != 0 ||
        !click_class_part(classification_classes, 0, QStyle::SE_ItemViewItemText, true) ||
        classification_classes->currentRow() != -1 ||
        color_classification.dataset_binding.samples.front().class_label != 0) {
        throw std::runtime_error("CL class selection did not toggle independently of the annotation");
    }
    owned_workspace.bind(&model_graph, classification_node);
    owned_workspace.activate_step(studio::TaskWorkspace::Step::Annotation);
    application.processEvents();
    if (classification_classes->item(0)->icon().pixmap(14, 14).toImage().pixelColor(7, 7) != QColor("#CC7812")) {
        throw std::runtime_error("CL class color was not restored from the TaskNode");
    }
    owned_workspace.hide();
    for (const int owner : {2, second_model_node}) {
        owned_workspace.bind(&model_graph, owner);
        const auto lists = owned_workspace.findChildren<QTreeWidget*>("projectModelBrowserList");
        if (lists.empty()) throw std::runtime_error("Task model browsers are missing");
        const QString expected = owner == 2 ? "Route model" : "Independent Node model";
        for (const auto* list : lists)
            if (list->topLevelItemCount() != 1 || !list->topLevelItem(0)->text(0).contains(expected))
                throw std::runtime_error("Training/Inference/Results browser used another TaskNode's models");
    }
    auto& result_task = std::get<studio::TaskNodeConfig>(model_graph.node(2).config);
    result_task.model_list.entries().front().weights.pop_back(); // Leave the TensorRT cell empty.
    auto extra_branch = result_task.model_list.entries().front().weights.front();
    extra_branch.id = "libtorch_alternate";
    result_task.model_list.entries().front().weights.push_back(extra_branch);
    extra_branch.id = "no_result";
    result_task.model_list.entries().front().weights.push_back(extra_branch);
    auto another_model = result_task.model_list.entries().front();
    another_model.id = "another_model"; another_model.name = "Another model";
    result_task.model_list.entries().push_back(another_model);
    for (const std::string& branch : {std::string("libtorch_fp32"), std::string("libtorch_alternate"), std::string("onnx_fp32")}) {
        studio::InferenceResultSet result;
        result.model_id = "route_model"; result.weight_id = branch;
        const auto& sample = result_task.dataset_binding.samples.front();
        jocelin::result::sg::SgResult value;
        value.image_path = sample.image_paths.front();
        const QImage original_image(QString::fromStdString(value.image_path));
        value.image_width = original_image.width(); value.image_height = original_image.height();
        value.mean_confidence = branch == "onnx_fp32" ? 0.5 : branch == "libtorch_fp32" ? 0.25 : 0.75;
        value.metrics.prediction.confidence_count = 1;
        value.metrics.prediction.confidence_sum = value.mean_confidence;
        jocelin::result::sg::SgResult::Component component;
        component.label = 1; component.interest = true;
        component.region.vRun.emplace_back(1, 1, 3, 1);
        value.components.push_back(component);
        if (branch == "libtorch_fp32") {
            value.metrics.available = true;
            value.metrics.confusion_matrix = {{5, 1}, {2, 7}};
        }
        result.samples.push_back({sample.sample_id, value});
        result_task.runtime.results.push_back(result);
    }
    owned_workspace.bind(&model_graph, 2);
    auto* annotation_models = owned_workspace.findChild<QWidget*>("annotationProjectModelBrowser");
    auto* annotation_model_rows = annotation_models ? annotation_models->findChild<QTreeWidget*>("projectModelBrowserList") : nullptr;
    auto* annotation_branch = annotation_model_rows && annotation_model_rows->topLevelItemCount() > 0
        ? qobject_cast<QComboBox*>(annotation_model_rows->itemWidget(annotation_model_rows->topLevelItem(0), 1)) : nullptr;
    QComboBox* annotation_weight = owned_workspace.findChild<QComboBox*>("annotationWeightBranch");
    QLabel* annotation_result = owned_workspace.findChild<QLabel*>("segmentationAnnotationResultDetails");
    auto* result_model = owned_workspace.findChild<QComboBox*>("resultsModelSelector");
    auto* result_branch = owned_workspace.findChild<QComboBox*>("resultsWeightBranch");
    QTreeWidget* inference_rows = model_rows(owned_workspace, "inferenceProjectModelBrowser");
    QWidget* libtorch_cell = inference_rows && inference_rows->topLevelItemCount() > 0
        ? inference_rows->itemWidget(inference_rows->topLevelItem(0), 1) : nullptr;
    QComboBox* inference_branch = libtorch_cell ? libtorch_cell->findChild<QComboBox*>("projectModelWeightBranch") : nullptr;
    QCheckBox* inference_check = branch_check(inference_rows, 1);
    QPushButton* owned_start = owned_workspace.findChild<QPushButton*>("inferenceStartButton");
    auto* result_table = owned_workspace.findChild<QTableWidget*>("taskResultsTable");
    studio::ImageResultCanvas* infer_canvas = dynamic_cast<studio::ImageResultCanvas*>(
        owned_workspace.findChild<QWidget*>("inferenceSegmentationCanvas"));
    auto* annotation_canvas = dynamic_cast<studio::MaskCanvas*>(owned_workspace.findChild<QWidget*>("segmentationMaskCanvas"));
    if (!annotation_branch || !annotation_weight || !annotation_result || !result_model || !result_branch || !inference_branch || !inference_check || !owned_start ||
        !result_table || !infer_canvas || !annotation_canvas) {
        throw std::runtime_error("branch result selectors or previews missing");
    }
    using Step = studio::TaskWorkspace::Step;
    owned_workspace.activate_step(Step::Annotation);
    for (const auto& branch : {QString("libtorch_alternate"), QString("libtorch_fp32"), QString("no_result")}) {
        const int index = annotation_branch->findData(branch);
        if (index < 0) {
            throw std::runtime_error("Annotation weight branch is missing from its model cell");
        }
        annotation_branch->setCurrentIndex(index);
        QMetaObject::invokeMethod(annotation_branch, "activated", Qt::DirectConnection, Q_ARG(int, index));
        owned_workspace.activate_step(Step::Inference);
        owned_workspace.activate_step(Step::Results);
        const bool available = branch != "no_result";
        if (annotation_weight->currentData().toString() != branch ||
            result_branch->currentData().toString() != branch ||
            result_model->currentData().toString() != "route_model" ||
            inference_check->isChecked() || owned_start->isEnabled() || result_table->rowCount() != (available ? 1 : 0) ||
            infer_canvas->has_prediction_overlay() != available || annotation_canvas->has_prediction_overlay() != available) {
            throw std::runtime_error("branch selection did not synchronize Results/Inference/Annotation or empty state");
        }
        owned_workspace.activate_step(Step::Annotation);
    }
    owned_workspace.activate_step(Step::Results);
    result_branch->setCurrentIndex(result_branch->findData("onnx_fp32"));
    owned_workspace.activate_step(Step::Annotation);
    if (annotation_weight->currentData().toString() != "onnx_fp32" || !annotation_canvas->has_prediction_overlay() ||
        !annotation_result->text().contains("0.5000")) {
        throw std::runtime_error("Results branch selection did not refresh the Annotation prediction");
    }
    auto* confusion_matrix = owned_workspace.findChild<QTableWidget*>("segmentationAnnotationConfusionMatrix");
    if (!confusion_matrix || !confusion_matrix->isHidden()) {
        throw std::runtime_error("result without a pixel-count matrix still showed the table");
    }
    annotation_weight->setCurrentIndex(annotation_weight->findData("no_result"));
    owned_workspace.activate_step(Step::Results);
    if (result_branch->currentData().toString() != "no_result" || result_table->rowCount() != 0 ||
        annotation_canvas->has_prediction_overlay() || !annotation_result->text().contains("No inference result")) {
        throw std::runtime_error("Annotation branch without a result did not clear both views");
    }
    owned_workspace.activate_step(Step::Annotation);
    annotation_weight->setCurrentIndex(annotation_weight->findData("libtorch_alternate"));
    owned_workspace.activate_step(Step::Results);
    if (result_branch->currentData().toString() != "libtorch_alternate" || !annotation_result->text().contains("0.7500") ||
        inference_check->isChecked() || owned_start->isEnabled()) {
        throw std::runtime_error("Annotation branch selector did not restore the exact result independently of Infer");
    }
    const int saved_branch_index = result_branch->findData("libtorch_fp32");
    result_branch->setCurrentIndex(saved_branch_index);
    owned_workspace.activate_step(Step::Annotation);
    if (saved_branch_index < 0 || result_branch->currentData().toString() != "libtorch_fp32" ||
        annotation_weight->currentData().toString() != "libtorch_fp32") {
        throw std::runtime_error("Results weight selector did not select its exact branch");
    }
    if (confusion_matrix->isHidden() || confusion_matrix->rowCount() != 2 ||
        confusion_matrix->columnCount() != 2 ||
        confusion_matrix->horizontalHeaderItem(0)->text() != "background" ||
        confusion_matrix->horizontalHeaderItem(1)->text() != "foreground" ||
        confusion_matrix->verticalHeaderItem(1)->text() != "foreground" ||
        confusion_matrix->item(0, 0)->text() != "5" ||
        confusion_matrix->item(1, 0)->text() != "2" ||
        confusion_matrix->item(1, 1)->text() != "7") {
        throw std::runtime_error("SG confusion matrix did not show the selected labeled result");
    }
    owned_workspace.activate_step(Step::Inference);
    const int alternate_index = inference_branch->findData("libtorch_alternate");
    inference_branch->setCurrentIndex(alternate_index);
    QMetaObject::invokeMethod(inference_branch, "activated", Qt::DirectConnection, Q_ARG(int, alternate_index));
    inference_check->click();
    if (alternate_index < 0 || annotation_weight->currentData().toString() != "libtorch_alternate" ||
        !owned_start->isEnabled() || inference_rows->topLevelItem(0)->checkState(0) != Qt::PartiallyChecked) {
        throw std::runtime_error("Inference branch selection did not update Results");
    }
    const int first_branch_index = inference_branch->findData("libtorch_fp32");
    inference_branch->setCurrentIndex(first_branch_index);
    QMetaObject::invokeMethod(inference_branch, "activated", Qt::DirectConnection, Q_ARG(int, first_branch_index));
    if (first_branch_index < 0 || inference_check->isChecked() || !owned_start->isEnabled() ||
        annotation_weight->currentData().toString() != "libtorch_alternate") {
        throw std::runtime_error("Changing the format dropdown changed the checked branch");
    }
    inference_check->click();
    if (owned_start->isEnabled()) {
        throw std::runtime_error("Multiple checked branches enabled inference");
    }
    inference_check->click();
    QTreeWidgetItem* inference_row = inference_rows->topLevelItem(0);
    inference_row->setCheckState(0, Qt::Checked);
    QLabel* owned_checked_weight = owned_workspace.findChild<QLabel*>("inferenceCheckedWeight");
    if (!inference_check->isChecked() || owned_start->isEnabled() || !owned_checked_weight ||
        !owned_checked_weight->text().contains("5")) {
        throw std::runtime_error("Checking a model row did not include every branch");
    }
    inference_row->setCheckState(0, Qt::Unchecked);
    if (inference_check->isChecked() || owned_start->isEnabled()) {
        throw std::runtime_error("Unchecking a model row retained branch checks");
    }
    owned_workspace.activate_step(Step::Annotation);
    QTreeWidgetItem* annotation_row = annotation_model_rows->topLevelItem(0);
    QMetaObject::invokeMethod(annotation_model_rows, "itemClicked", Qt::DirectConnection,
                              Q_ARG(QTreeWidgetItem*, annotation_row), Q_ARG(int, 4));
    if (annotation_weight->currentData().toString() != "libtorch_alternate" || !annotation_canvas->has_prediction_overlay()) {
        throw std::runtime_error("Clicking an empty Annotation format cell cleared the selected branch");
    }
    if (!annotation_model_rows || annotation_model_rows->topLevelItemCount() != 2)
        throw std::runtime_error("Annotation has no Node ModelList row selector");
    annotation_model_rows->setCurrentItem(annotation_model_rows->topLevelItem(1));
    if (annotation_canvas->has_prediction_overlay()) {
        throw std::runtime_error("Annotation model row selection did not clear missing results");
    }
    annotation_model_rows->setCurrentItem(annotation_model_rows->topLevelItem(0));
    if (annotation_weight->currentData().toString() != "libtorch_alternate" || !annotation_canvas->has_prediction_overlay()) {
        throw std::runtime_error("Annotation model row selection did not restore its exact branch");
    }
    owned_workspace.bind(&model_graph, second_model_node);
    owned_workspace.activate_step(Step::Annotation);
    owned_workspace.activate_step(Step::Inference);
    owned_workspace.activate_step(Step::Results);
    if (result_table->rowCount() != 0 || infer_canvas->has_prediction_overlay() || annotation_canvas->has_prediction_overlay()) {
        throw std::runtime_error("same-id result leaked into another TaskNode's previews");
    }
    auto* route_device_type =
        route_workspace.findChild<QComboBox*>("inferenceDeviceType");
    QTreeWidget* route_rows = model_rows(route_workspace, "inferenceProjectModelBrowser");
    QPushButton* route_start = route_workspace.findChild<QPushButton*>("inferenceStartButton");
    QCheckBox* route_onnx = branch_check(route_rows, 2);
    QCheckBox* route_openvino = branch_check(route_rows, 3);
    QCheckBox* route_tensorrt = branch_check(route_rows, 4);
    if (!route_device_type || route_device_type->currentText() != "CPU" ||
        !route_start || route_start->isEnabled() || !route_onnx || !route_openvino || !route_tensorrt) {
        return 92;
    }
    // Checking a weight of a patch-trained model shows its read-only patch
    // geometry and locks the morphology switch; switching back releases it.
    // Whole-image first: turn morphology off and apply the Task preference.
    const QString patch_assets = root.filePath("patch-model-assets");
    QDir().mkpath(patch_assets);
    QFile patch_record(QDir(patch_assets).filePath("run.json"));
    if (!patch_record.open(QIODevice::WriteOnly)) {
        throw std::runtime_error("cannot write the patch model record");
    }
    patch_record.write(QJsonDocument(QJsonObject{
        {"by_patch", true},
        {"patch_size", QJsonArray{128, 256}},
        {"step_size", QJsonArray{64, 128}}}).toJson());
    patch_record.close();
    route_service.task().model_list.entries().front().asset_directory = patch_assets.toStdString();
    QCheckBox* route_libtorch = branch_check(route_rows, 1);
    auto* repair = route_workspace.findChild<QComboBox*>("inferencePatchRepair");
    QLabel* patch_info = route_workspace.findChild<QLabel*>("inferencePatchInfo");
    QCheckBox* morphology_switch = route_workspace.findChild<QCheckBox*>("sgFilterMorphology");
    QSpinBox* morphology_iterations = route_workspace.findChild<QSpinBox*>("sgFilterIterations");
    QSpinBox* morphology_radius = route_workspace.findChild<QSpinBox*>("sgFilterMorphRadius");
    QLineEdit* patch_confidence = route_workspace.findChild<QLineEdit*>("sgFilterPixelConfidence");
    QPushButton* patch_apply = route_workspace.findChild<QPushButton*>("inferenceFilterApply");
    QPushButton* patch_reset = route_workspace.findChild<QPushButton*>("inferenceFilterReset");
    if (!repair || !repair->isHidden() || !route_libtorch || !patch_info || !morphology_switch || !morphology_iterations || !morphology_radius ||
        !patch_reset || morphology_radius->minimum() != 1 || morphology_radius->value() != 1 ||
        !patch_confidence || !patch_apply || !patch_info->isHidden() || !morphology_switch->isEnabled()) {
        throw std::runtime_error("whole-image model showed patch geometry or locked morphology");
    }
    morphology_radius->setValue(2);
    patch_reset->click();
    if (morphology_radius->value() != 1) {
        throw std::runtime_error("filter reset did not restore the default morphology radius");
    }
    morphology_switch->setChecked(false);
    if (morphology_radius->isEnabled()) {
        throw std::runtime_error("morphology radius remained enabled while morphology was off");
    }
    patch_apply->click();
    if (route_service.task().inference_config.morphological_refine) {
        throw std::runtime_error("whole-image morphology preference was not applied");
    }
    route_libtorch->click();
    application.processEvents();
    if (repair->isHidden() || repair->currentIndex() != 0 || repair->count() != 3 ||
        patch_info->isHidden() || !patch_info->text().contains("128 × 256") ||
        !morphology_switch->isChecked() || morphology_switch->isEnabled() ||
        !morphology_iterations->isEnabled() || !morphology_radius->isEnabled()) {
        throw std::runtime_error("patch model did not show its patch geometry or lock morphology");
    }
    // Apply while locked commits the other parameters and leaves the Task preference alone.
    repair->setCurrentIndex(2);
    if (route_service.task().patch_repair != studio::PatchRepairMode::Strong) {
        throw std::runtime_error("Patch repair selection did not reach the task");
    }
    patch_confidence->setText("0.875");
    morphology_radius->setValue(2);
    patch_apply->click();
    if (route_service.task().inference_config.confidence_threshold != 0.875f ||
        route_service.task().inference_config.morphological_refine ||
        route_service.task().inference_config.morph_radius != 2) {
        throw std::runtime_error("locked Apply changed the whole-image morphology preference");
    }
    route_libtorch->click();
    application.processEvents();
    if (!patch_info->isHidden() || morphology_switch->isChecked() ||
        !morphology_switch->isEnabled() || route_start->isEnabled() ||
        route_service.task().inference_config.confidence_threshold != 0.875f) {
        throw std::runtime_error("returning to a whole-image model lost the saved preferences");
    }
    for (QCheckBox* unavailable : {route_openvino, route_tensorrt}) {
        unavailable->click();
        if (!unavailable->isChecked() || route_start->isEnabled()) {
            return 93;
        }
        unavailable->click();
    }
    route_onnx->click();
    studio::InferenceLaunchRequest launched;
    route_workspace.start_requested = [&launched](const studio::InferenceLaunchRequest& request) { launched = request; };
    route_start->click();
    if (launched.model_id != "route_model" || launched.weight_id != "onnx_fp32") {
        return 93;
    }
    if (inference_images->count() != 1 ||
        !inference_images->item(0)->text().startsWith("img_00001.png") ||
        !inference_images->item(0)->toolTip().contains("Original name: sample.png"))
        return 27;
    if (inference_images->selectionMode() !=
            QAbstractItemView::ExtendedSelection)
        return 30;
    auto* inference_start =
        window.findChild<QPushButton*>("inferenceStartButton");
    auto* inference_scope =
        window.findChild<QLabel*>("inferenceScopeSummary");
    if (!inference_start || !inference_scope)
        return 76;
    const QString all_scope_text = inference_scope->text();
    const QString all_action_text = inference_start->text();
    if (all_scope_text.isEmpty() || all_action_text.isEmpty())
        return 76;
    if (!task_config.inference_use_all_images || !task_config.inference_images.empty())
        return 77;
    inference_images->item(0)->setSelected(true);
    application.processEvents();
    if (inference_scope->text() == all_scope_text ||
        !task_config.inference_use_all_images ||
        !task_config.inference_images.empty())
        return 31;

    window.findChild<QPushButton*>("workspaceStep6Button")->click();
    application.processEvents();
    if (!window.findChild<QTableWidget*>("taskResultsTable")) return 24;
    auto* results_empty =
        window.findChild<QWidget*>("taskResultsEmptyState");
    auto* results_content =
        window.findChild<QWidget*>("taskResultsContent");
    if (!results_empty || !results_empty->isVisible() ||
        !results_content || results_content->isVisible())
        return 32;

    window.findChild<QToolButton*>("taskWorkspaceBackButton")->click();
    application.processEvents();
    window.findChild<QPushButton*>("addTask_clsButton")->click();
    const auto& classification = std::get<studio::TaskNodeConfig>(scene->model()->node(3).config);
    if (classification.task != "cls" ||
        classification.model_index != 0 || classification.model_scale != "s" ||
        scene->model()->connections().size() != 1)
        return 45;
    studio::ProjectManager import_project;
    const int import_node_id = import_project.active_workflow().document.graph.add_task_node({"cls"});
    import_project.active_workflow().document.positions.emplace(import_node_id, QPointF(0, 0));
    const int independent_node_id = import_project.active_workflow().document.graph.add_task_node({"cls"});
    import_project.active_workflow().document.positions.emplace(independent_node_id, QPointF(200, 0));
    const QString import_project_root = root.filePath("import-project");
    import_project.save_project(import_project_root);
    studio::MainWindow import_window;
    import_window.show();
    QString selected_file = import_project.project_file();
    bool specified_target = false;
    QString import_error;
    QTimer import_dialog_driver;
    int dialog_ticks = 0;
    QObject::connect(&import_dialog_driver, &QTimer::timeout, [&] {
        auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if (!dialog) return;
        if (++dialog_ticks > 500) {
            import_error = "model import dialog timed out";
            dialog->reject();
            return;
        }
        if (auto* files = qobject_cast<QFileDialog*>(dialog)) {
            files->selectFile(selected_file);
            QMetaObject::invokeMethod(files, "accept", Qt::DirectConnection);
        } else if (dialog->objectName() == "importModelSpecDialog") {
            auto* spec = dialog->findChild<QComboBox*>("importModelSpec");
            int nano_option = -1;
            if (spec) {
                for (int option = 0; option < spec->count(); ++option) {
                    if (spec->itemData(option).toInt() == 0 &&
                        spec->itemData(option, Qt::UserRole + 1).toString() == "n") {
                        nano_option = option;
                        break;
                    }
                }
            }
            if (nano_option < 0) {
                dialog->reject();
                return;
            }
            spec->setCurrentIndex(nano_option);
            dialog->findChild<QSpinBox*>("importImageWidth")->setValue(64);
            dialog->findChild<QSpinBox*>("importImageHeight")->setValue(64);
            dialog->findChild<QSpinBox*>("importClassCount")->setValue(2);
            specified_target = true;
            dialog->accept();
        } else if (auto* message = qobject_cast<QMessageBox*>(dialog)) {
            import_error = message->text();
            message->accept();
        }
    });
    import_dialog_driver.start(10);
    import_window.findChild<QAction*>("openProjectAction")->trigger();
    import_dialog_driver.stop();
    studio::NodeWorkspace* import_workspace = nullptr;
    for (auto* widget : import_window.findChildren<QWidget*>())
        if (auto* candidate = dynamic_cast<studio::NodeWorkspace*>(widget))
            import_workspace = candidate;
    if (!import_workspace || !import_error.isEmpty())
        throw std::runtime_error("cannot open model-import project: " + import_error.toStdString());
    for (const bool matching : {true, false}) {
        const QString source = root.filePath(matching ? "external.pt" : "unmatched.pt");
        torch::serialize::OutputArchive weights;
        if (matching) {
            torch::serialize::OutputArchive classifier;
            classifier.write("bias", torch::full({2}, 4.5));
            torch::serialize::OutputArchive network;
            network.write("classifier", classifier);
            weights.write("network", network);
        } else {
            weights.write("external_only", torch::ones({1}));
        }
        weights.save_to(source.toStdString());
        selected_file = source;
        specified_target = false;
        dialog_ticks = 0;
        import_dialog_driver.start(10);
        import_workspace->import_model_requested(import_node_id);
        import_dialog_driver.stop();
        if (!specified_target || !import_error.isEmpty())
            throw std::runtime_error("target specification/import failed: " + import_error.toStdString());
        studio::ProjectManager reopened;
        reopened.open_project(import_project.project_file());
        if (!studio::TaskWorkspaceService(reopened.active_workflow().document.graph, independent_node_id).models().empty())
            throw std::runtime_error("model import changed another TaskNode's ModelList");
        if (studio::TaskWorkspaceService(reopened.active_workflow().document.graph, import_node_id).models().size() != (matching ? 1 : 2))
            throw std::runtime_error("external import did not create an independent model row");
        const auto& imported_model = studio::TaskWorkspaceService(reopened.active_workflow().document.graph, import_node_id).models().back();
        if (imported_model.task != jocelin::config::ToolType::Cls || imported_model.model_index != 0 ||
            imported_model.model_scale != jocelin::config::ModelScale::N ||
            imported_model.training_status != jocelin::model::ModelTrainingStatus::Imported ||
            imported_model.imported_from_software_training || !imported_model.classes.empty() ||
            imported_model.weights.size() != 1 || imported_model.weights.front().format != jocelin::config::WeightType::LibTorch)
            throw std::runtime_error("imported model identity or weight branch changed: " +
                jocelin::config::to_string(imported_model.task) + "/" + std::to_string(imported_model.model_index) +
                "/" + jocelin::config::to_string(imported_model.model_scale) + " classes=" +
                std::to_string(imported_model.classes.size()) + " weights=" + std::to_string(imported_model.weights.size()) +
                " status=" + jocelin::model::to_string(imported_model.training_status));
        const auto& weight = imported_model.weights.front();
        const auto metadata = jocelin::checkpoint::inspect_checkpoint(weight.path);
        if (metadata.resumable() || metadata.num_classes != 2 || metadata.model_spec() != "cls-n-0")
            throw std::runtime_error("external import fabricated training state or lost the target");
        QFile load_report(QDir(QString::fromStdString(imported_model.asset_directory)).filePath("libtorch_fp32-load-report.txt"));
        if (!load_report.open(QIODevice::ReadOnly) ||
            !load_report.readAll().startsWith(matching ? "loaded=1 " : "loaded=0 "))
            throw std::runtime_error("external import report was not persisted");
        if (matching) {
            torch::serialize::InputArchive saved, network, classifier;
            saved.load_from(weight.path);
            saved.read("network", network);
            network.read("classifier", classifier);
            torch::Tensor bias;
            classifier.read("bias", bias);
            if (!bias.eq(4.5).all().item<bool>())
                throw std::runtime_error("Qt import did not use Core name/shape matching");
        }
    }
    // A second Node independently creates model_1; deletion must resolve its owner first.
    specified_target = false;
    dialog_ticks = 0;
    import_dialog_driver.start(10);
    import_workspace->import_model_requested(independent_node_id);
    import_dialog_driver.stop();
    if (!specified_target || !import_error.isEmpty())
        throw std::runtime_error("independent Node model import failed: " + import_error.toStdString());
    studio::ProjectManager managed;
    managed.open_project(import_project.project_file());
    const auto* independent = studio::TaskWorkspaceService(managed.active_workflow().document.graph, independent_node_id)
        .find_model("model_1");
    const auto* original = studio::TaskWorkspaceService(managed.active_workflow().document.graph, import_node_id)
        .find_model("model_1");
    if (!independent || !original || independent->asset_directory == original->asset_directory)
        throw std::runtime_error("same-id models did not get separate Node assets");
    const QString independent_asset = QString::fromStdString(independent->asset_directory);
    const QString original_asset = QString::fromStdString(original->asset_directory);
    const auto original_inference_root = QFileInfo(managed.node_models_directory(import_node_id)).absolutePath() + "/inference";
    const auto independent_inference_root = QFileInfo(managed.node_models_directory(independent_node_id)).absolutePath() + "/inference";
    const auto original_inference = original_inference_root + "/model_1/libtorch_fp32";
    const auto independent_inference = independent_inference_root + "/model_1/libtorch_fp32";
    if (!QDir().mkpath(original_inference) || !QDir().mkpath(independent_inference))
        throw std::runtime_error("cannot create model inference cleanup fixtures");
    studio::ProjectStorage::write_atomic(original_inference + "/marker", "original");
    studio::ProjectStorage::write_atomic(independent_inference + "/marker", "peer");
    // Request preparation can fail after a branch is selected; its previous files must survive.
    QImage old_prediction(6, 4, QImage::Format_RGB888); old_prediction.fill(Qt::green);
    const auto old_heatmap = original_inference + "/old_heatmap.png";
    const auto old_input = root.filePath("inference-input.png");
    if (!old_prediction.save(old_heatmap) || !old_prediction.save(old_input))
        throw std::runtime_error("cannot prepare previous inference artifacts");
    auto& failed_task = std::get<studio::TaskNodeConfig>(managed.active_workflow().document.graph.node(import_node_id).config);
    studio::TaskSampleBinding old_sample; old_sample.sample_id = "old-sample";
    failed_task.dataset_binding.samples = {old_sample};
    studio::InferenceResultSet old_result;
    old_result.model_id = "model_1"; old_result.weight_id = "libtorch_fp32";
    old_result.result_directory = original_inference.toStdString();
    jocelin::result::cls::ClsResult old_value;
    old_value.image_path = old_input.toStdString(); old_value.save_dir = old_result.result_directory;
    old_value.heatmap_path = old_heatmap.toStdString(); old_value.predicted_class = 0;
    old_value.confidence = 0.8; old_value.probabilities = {0.8, 0.2};
    old_result.samples.push_back({"old-sample", old_value});
    failed_task.runtime.results = {old_result}; failed_task.runtime.inference_status = "completed";
    managed.save_project();
    const auto previous_json = studio::ProjectStorage::read(original_inference + "/result.json");
    const auto previous_heatmap = studio::ProjectStorage::read(old_heatmap);
    selected_file = import_project.project_file();
    import_dialog_driver.start(10);
    import_window.findChild<QAction*>("openProjectAction")->trigger();
    import_dialog_driver.stop();
    if (!import_error.isEmpty()) throw std::runtime_error("cannot reopen failure fixture");
    import_dialog_driver.start(10);
    import_workspace->infer_requested(import_node_id,
        {"model_1", "libtorch_fp32", jocelin::config::cpu_device()});
    import_dialog_driver.stop();
    if (import_error.isEmpty() || studio::ProjectStorage::read(original_inference + "/result.json") != previous_json ||
        studio::ProjectStorage::read(old_heatmap) != previous_heatmap)
        throw std::runtime_error("failed inference request destroyed previous branch files");
    import_error.clear();
    managed.open_project(import_project.project_file());
    if (std::get<studio::TaskNodeConfig>(managed.active_workflow().document.graph.node(import_node_id).config)
            .runtime.inference_status != "completed" ||
        !QDir(QFileInfo(original_inference).absolutePath()).entryList(
            {".libtorch_fp32.pending-*"}, QDir::Dirs | QDir::Hidden | QDir::NoDotAndDotDot).isEmpty())
        throw std::runtime_error("failed inference changed the persisted result status or leaked pending output");
    QTimer confirm_model_change;
    QObject::connect(&confirm_model_change, &QTimer::timeout, [&] {
        if (auto* message = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
            if (auto* yes = message->button(QMessageBox::Yes)) yes->click();
            else { import_error = message->text(); message->accept(); }
        }
    });
    confirm_model_change.start(10);
    import_workspace->delete_models_requested(import_node_id, {"model_1"});
    confirm_model_change.stop();
    managed.open_project(import_project.project_file());
    if (!import_error.isEmpty() || QFileInfo::exists(original_asset) || !QFileInfo::exists(independent_asset) ||
        QDir(original_inference).exists() || !QDir(independent_inference).exists() ||
        studio::TaskWorkspaceService(managed.active_workflow().document.graph, import_node_id).models().size() != 1 ||
        !studio::TaskWorkspaceService(managed.active_workflow().document.graph, independent_node_id).find_model("model_1"))
        throw std::runtime_error("Node model deletion touched another Node or failed to persist");
    if (!QDir().mkpath(original_inference_root + "/model_2/libtorch_fp32"))
        throw std::runtime_error("cannot create clear inference fixture");
    studio::ProjectStorage::write_atomic(original_inference_root + "/model_2/libtorch_fp32/marker", "clear me");
    confirm_model_change.start(10);
    import_workspace->clear_models_requested(import_node_id);
    confirm_model_change.stop();
    managed.open_project(import_project.project_file());
    if (!import_error.isEmpty() ||
        !studio::TaskWorkspaceService(managed.active_workflow().document.graph, import_node_id).models().empty() ||
        !studio::TaskWorkspaceService(managed.active_workflow().document.graph, independent_node_id).find_model("model_1") ||
        !QFileInfo::exists(independent_asset) || QDir(original_inference_root).exists() ||
        studio::ProjectStorage::read(independent_inference + "/marker") != "peer")
        throw std::runtime_error("Node model clear touched another Node or failed to persist");

    auto& peer_task = std::get<studio::TaskNodeConfig>(managed.active_workflow().document.graph.node(independent_node_id).config);
    auto* peer_model = peer_task.model_list.find("model_1");
    const QString peer_weight_path = QString::fromStdString(peer_model->weights.front().path);
    auto converted_weight = peer_model->weights.front();
    converted_weight.id = "onnx_fp32";
    converted_weight.format = jocelin::config::WeightType::Onnx;
    converted_weight.normalization.emplace();
    converted_weight.role = jocelin::model::WeightRole::Inference;
    converted_weight.parent_weight_id = "libtorch_fp32";
    converted_weight.path = QDir(independent_asset).filePath("model.onnx").toStdString();
    studio::ProjectStorage::write_atomic(QString::fromStdString(converted_weight.path), "onnx fixture");
    peer_task.model_list.add_weight("model_1", converted_weight);
    auto peer_result = old_result;
    peer_result.result_directory = independent_inference.toStdString();
    auto& peer_value = std::get<jocelin::result::cls::ClsResult>(peer_result.samples.front().result);
    peer_value.save_dir = peer_result.result_directory;
    peer_value.heatmap_path.clear();
    peer_task.runtime.results = {peer_result};
    managed.save_project();
    const QString peer_catalog = QDir(managed.node_models_directory(independent_node_id)).filePath("model_list.json");
    const QByteArray catalog_before = studio::ProjectStorage::read(peer_catalog);
    const QString workflow_path = QDir(managed.root_directory()).filePath("workflows/workflow_1.json");
    const QByteArray workflow_before = studio::ProjectStorage::read(workflow_path);
    if (!QFile::remove(peer_weight_path)) {
        throw std::runtime_error("cannot remove a registered weight fixture");
    }
    bool cleanup = false;
    int missing_prompts = 0;
    QTimer missing_dialogs;
    QObject::connect(&missing_dialogs, &QTimer::timeout, [&] {
        if (auto* files = qobject_cast<QFileDialog*>(QApplication::activeModalWidget())) {
            files->selectFile(import_project.project_file());
            QMetaObject::invokeMethod(files, "accept", Qt::DirectConnection);
        } else if (auto* message = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
            if (message->windowTitle() == "Missing model assets") {
                ++missing_prompts;
                message->button(cleanup ? QMessageBox::Yes : QMessageBox::Cancel)->click();
            } else {
                import_error = message->text();
                message->accept();
            }
        }
    });
    for (bool accept_cleanup : {false, true}) {
        cleanup = accept_cleanup;
        missing_dialogs.start(10);
        import_window.findChild<QAction*>("openProjectAction")->trigger();
        missing_dialogs.stop();
        if (!cleanup && (studio::ProjectStorage::read(peer_catalog) != catalog_before ||
            studio::ProjectStorage::read(workflow_path) != workflow_before || !QDir(independent_inference).exists())) {
            throw std::runtime_error("cancelled missing-asset cleanup modified Project data");
        }
    }
    managed.open_project(import_project.project_file());
    peer_model = std::get<studio::TaskNodeConfig>(managed.active_workflow().document.graph.node(independent_node_id).config)
        .model_list.find("model_1");
    if (missing_prompts != 2 || !import_error.isEmpty() || !peer_model || peer_model->weights.size() != 1 ||
        peer_model->weights.front().id != "onnx_fp32" || QDir(independent_inference).exists()) {
        throw std::runtime_error("confirmed missing training weight cleanup lost another branch or retained inference");
    }
    // Removing the last weight must remove its model after reopening.
    confirm_model_change.start(10);
    import_workspace->delete_model_weight_requested(independent_node_id, "model_1", "onnx_fp32");
    confirm_model_change.stop();
    managed.open_project(import_project.project_file());
    if (std::get<studio::TaskNodeConfig>(managed.active_workflow().document.graph.node(independent_node_id).config)
        .model_list.find("model_1") != nullptr) {
        throw std::runtime_error("Qt retained a model after deleting its last weight");
    }

    const int next_node_before_clear = scene->model()->next_node_id();
    QTimer::singleShot(0, [] {
        if (auto* dialog = qobject_cast<QMessageBox*>(QApplication::activeModalWidget()))
            if (auto* yes = dialog->button(QMessageBox::Yes)) yes->click();
    });
    window.findChild<QAction*>("clearWorkflowAction")->trigger();
    if (!scene->model()->nodes().empty()) throw std::runtime_error("clear did not remove Nodes");
    window.findChild<QPushButton*>("addDatasetButton")->click();
    if (scene->model()->nodes().begin()->first != next_node_before_clear)
        throw std::runtime_error("clearing the workflow recycled a persistent Node id");

    QPushButton* add_detection = window.findChild<QPushButton*>("addTask_odButton");
    if (!add_detection) {
        throw std::runtime_error("OD TaskNode is missing from the node library");
    }
    const int detection_node = scene->model()->next_node_id();
    add_detection->click();
    studio::WorkflowGraph& detection_graph = *scene->model();
    std::get<studio::DatasetConfig>(detection_graph.node(next_node_before_clear).config).items =
        {{sample_path.toStdString(), {}, true, "od-sample"}};
    detection_graph.connect(next_node_before_clear, 0, detection_node, 0);
    studio::TaskWorkspaceService od_service(detection_graph, detection_node);
    const std::string forklift = "prediction-forklift";
    studio::ProjectModel od_model;
    od_model.training_run_id = "od-preview-fixture";
    od_model.asset_directory = root.filePath("od-preview-fixture").toStdString();
    od_model.task = jocelin::config::ToolType::Od;
    od_model.classes = {{forklift, "forklift"}};
    od_model.image_width = 640;
    od_model.image_height = 640;
    jocelin::model::ModelWeight preview;
    preview.id = "preview";
    preview.created_at = "2026-07-27T00:00:00Z";
    preview.path = QDir(QString::fromStdString(od_model.asset_directory)).filePath("yolov8n.pt").toStdString();
    preview.format = jocelin::config::WeightType::LibTorch;
    preview.role = jocelin::model::WeightRole::Training;
    od_model.weights.push_back(preview);
    preview.id = "no_result";
    preview.role = jocelin::model::WeightRole::Inference;
    od_model.weights.push_back(preview);
    od_model = od_service.add_model(od_model);
    jocelin::result::od::OdInferenceResult prediction;
    jocelin::result::od::OdResult predicted_sample;
    predicted_sample.image_path = sample_path.toStdString();
    predicted_sample.source_size = {sample.width(), sample.height()};
    predicted_sample.detections = {{0, {0, 74, 41, 20, 36}, 0.94f}};
    prediction.samples.push_back(predicted_sample);
    od_service.record_inference_result(prediction, od_model.id, "preview", "fixture-result");

    scene->node_activated(detection_node);
    studio::TaskWorkspace* detection_workspace =
        dynamic_cast<studio::TaskWorkspace*>(window.findChild<QWidget*>("taskWorkspace"));
    if (!detection_workspace) {
        throw std::runtime_error("OD TaskNode did not open its workspace");
    }
    detection_workspace->activate_step(studio::TaskWorkspace::Step::Annotation);
    if (detection_workspace->active_step() != studio::TaskWorkspace::Step::Annotation) {
        throw std::runtime_error("OD workspace did not open the Annotation step");
    }
    application.processEvents();
    QWidget* od_canvas = detection_workspace->findChild<QWidget*>("odAnnotationCanvas");
    QListWidget* od_samples = detection_workspace->findChild<QListWidget*>("odAnnotationSamples");
    QToolButton* od_save = detection_workspace->findChild<QToolButton*>("odSaveBoxes");
    if (!od_canvas || !od_samples || od_samples->count() != 1 || !od_save || !od_canvas->isVisible()) {
        throw std::runtime_error("OD Annotation did not load the connected sample");
    }
    QComboBox* od_branch = detection_workspace->findChild<QComboBox*>("annotationWeightBranch");
    QCheckBox* od_predictions = detection_workspace->findChild<QCheckBox*>("odShowPredictions");
    const QImage visible_prediction = od_canvas->grab().toImage();
    od_predictions->click();
    const QImage hidden_prediction = od_canvas->grab().toImage();
    od_predictions->click();
    od_branch->setCurrentIndex(od_branch->findData("no_result"));
    if (visible_prediction == hidden_prediction || od_canvas->grab().toImage() != hidden_prediction) {
        throw std::runtime_error("OD prediction layer did not follow visibility and exact weight branch");
    }

    const QRectF image = studio::ImageViewportTransform{}.target_rect(sample.size(), od_canvas->size());
    const QPoint start = (image.topLeft() + QPointF(image.width() * 0.12, image.height() * 0.20)).toPoint();
    const QPoint end = (image.topLeft() + QPointF(image.width() * 0.42, image.height() * 0.60)).toPoint();
    const auto send_mouse = [od_canvas](QEvent::Type type, const QPoint& position) {
        QMouseEvent event(type, position, type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton,
                          type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(od_canvas, &event);
    };
    const auto draw_box = [&](const QString& new_class, bool accept, bool expect_board = true) {
        send_mouse(QEvent::MouseButtonPress, start);
        send_mouse(QEvent::MouseMove, end);
        bool matched = !expect_board;
        QTimer picker;
        QObject::connect(&picker, &QTimer::timeout, [&] {
            QDialog* board = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!board) {
                return;
            }
            QLineEdit* name = board->findChild<QLineEdit*>("annotationNewClassName");
            QComboBox* existing = board->findChild<QComboBox*>("annotationExistingClass");
            QDialogButtonBox* buttons = board->findChild<QDialogButtonBox*>();
            matched = expect_board && board->objectName() == "annotationClassBoard" && name && existing && buttons;
            if (matched && !new_class.isEmpty()) {
                name->setText(new_class);
            }
            if (matched && accept) {
                buttons->button(QDialogButtonBox::Ok)->click();
            } else {
                board->reject();
            }
        });
        picker.start(10);
        send_mouse(QEvent::MouseButtonRelease, end);
        return matched;
    };
    const auto& od_target = od_service.binding().samples.front();
    if (!draw_box("discarded class", false) || od_save->isEnabled() ||
        !od_target.bbox_comps.empty() || !od_service.binding().classes.empty()) {
        throw std::runtime_error("Cancelling the OD Board committed a class or dirtied a box");
    }
    if (!draw_box("person", true) || !od_save->isEnabled() || !od_target.bbox_comps.empty() ||
        od_service.binding().classes.size() != 1 || od_service.binding().classes.front().name != "person") {
        throw std::runtime_error("OD Board could not create the first class and draft its box");
    }
    od_save->click();
    if (od_target.bbox_comps.size() != 1 || od_target.bbox_comps.front().score ||
        od_target.bbox_comps.front().class_label != 0 || od_target.annotation_state != "annotated") {
        throw std::runtime_error("OD save did not commit the chosen stable class to the sample");
    }
    const jocelin::geo::RotatedBBox before = od_target.bbox_comps.front().box;
    QListWidget* od_classes = detection_workspace->findChild<QListWidget*>("odClassList");
    if (!od_classes || !od_classes->selectedItems().isEmpty()) {
        throw std::runtime_error("OD Board selected a class for subsequent boxes");
    }
    od_classes->setCurrentRow(0);
    if (!draw_box({}, false, false) || !od_save->isEnabled()) {
        throw std::runtime_error("OD opened the Board despite a selected class");
    }
    od_save->click();
    if (od_target.bbox_comps.size() != 2 || od_target.bbox_comps.back().class_label != 0) {
        throw std::runtime_error("OD box did not use the selected class");
    }
    detection_workspace->findChild<QToolButton*>("odUndo")->click();
    od_save->click();
    od_classes->setCurrentRow(-1);
    if (!draw_box({}, true) || !od_save->isEnabled()) {
        throw std::runtime_error("OD Board could not assign an existing class");
    }
    detection_workspace->findChild<QToolButton*>("odUndo")->click();
    const QPoint inside = (start + end) / 2;
    const QPoint shifted = inside + QPoint(qRound(image.width() / 5.0), 0);
    send_mouse(QEvent::MouseButtonDblClick, inside);
    send_mouse(QEvent::MouseButtonRelease, inside);
    send_mouse(QEvent::MouseButtonPress, inside);
    send_mouse(QEvent::MouseMove, shifted);
    send_mouse(QEvent::MouseButtonRelease, shifted);
    od_save->click();
    const jocelin::geo::RotatedBBox after = od_target.bbox_comps.front().box;
    if (after.cx() <= before.cx() || after.cy() != before.cy() ||
        after.w() != before.w() || after.h() != before.h() || after.theta != 0.0) {
        throw std::runtime_error("Double-click translation did not preserve OD geometry");
    }
    detection_workspace->findChild<QToolButton*>("odUndo")->click();
    od_save->click();
    if (od_target.bbox_comps.front().box.cx() != before.cx()) {
        throw std::runtime_error("Undo did not restore the OD box position");
    }
    detection_workspace->findChild<QToolButton*>("odRedo")->click();
    od_save->click();
    if (od_target.bbox_comps.front().box.cx() != after.cx()) {
        throw std::runtime_error("Redo did not restore the OD box move");
    }
    send_mouse(QEvent::MouseButtonDblClick, shifted);
    send_mouse(QEvent::MouseButtonRelease, shifted);
    detection_workspace->findChild<QToolButton*>("odDeleteBox")->click();
    od_save->click();
    if (!od_target.bbox_comps.empty() || od_target.annotation_state != "unannotated") {
        throw std::runtime_error("OD Samples did not refresh after saving removal of the last box");
    }
    QTimer review;
    QObject::connect(&review, &QTimer::timeout, [&] {
        QMenu* menu = qobject_cast<QMenu*>(QApplication::activePopupWidget());
        if (menu && menu->parentWidget() == od_samples) {
            QAction* action = menu->findChild<QAction*>("annotationSetAsEmptyAction");
            if (action) {
                action->trigger();
                menu->close();
            }
        }
    });
    review.start(10);
    Q_EMIT od_samples->customContextMenuRequested(od_samples->visualItemRect(od_samples->item(0)).center());
    review.stop();
    if (!od_target.bbox_comps.empty() || od_target.annotation_state != "annotated") {
        throw std::runtime_error("OD Samples did not display the confirmed empty sample as annotated");
    }
    return 0;
} catch (...) {
    std::cerr << jocelin::exception::message(std::current_exception()) << '\n';
    return 100;
}
