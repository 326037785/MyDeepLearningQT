#include "app/main_window.h"
#include "modules/task/ui/pages/augmentation_dialog.h"
#include <QDoubleSpinBox>
#include <QTreeWidget>
#include "modules/project/application/project_manager.h"
#include "modules/project/ui/project_module.h"
#include "modules/project/ui/dialogs/new_project_dialog.h"
#include "modules/project/ui/project_home.h"
#include "modules/project/storage/recent_project_store.h"
#include "modules/settings/application/ui_language.h"
#include "modules/workflow/ui/workflow_module.h"
#include "modules/workflow/ui/workflow_scene.h"

#include <QAction>
#include <QApplication>
#include <QComboBox>
#include <QDialog>
#include <QDir>
#include <QDockWidget>
#include <QFileDialog>
#include <QFileInfo>
#include <QGraphicsView>
#include <QInputDialog>
#include <QLabel>
#include <QMenu>
#include <QMenuBar>
#include <QMouseEvent>
#include <QPointer>
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>
#include <QSpinBox>
#include <QTableWidget>
#include <QTabBar>
#include <QTemporaryDir>
#include <QTimer>
#include <QToolButton>
#include <QTranslator>
#include <QtTest/QTest>

#include <iostream>
#include <stdexcept>

namespace {

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

void check_augmentation_preview() {
    jocelin::config::Augment settings;
    settings.rotation_ranges = {{-30, -10}, {10, 30}};
    studio::AugmentationDialog dialog(jocelin::config::ToolType::Sg, settings);
    dialog.show();
    auto* source = dialog.findChild<QComboBox*>("augmentationImageSource");
    auto* tree = dialog.findChild<QTreeWidget*>("augmentationOperatorCatalog");
    auto* canvas = dialog.findChild<QWidget*>("augmentationCanvas");
    require(source && tree && canvas, "augmentation preview is missing");
    require(QTest::qWaitFor([source] { return source->isEnabled(); }, 5000),
            "built-in preview failed to load");
    for (int i = 0; i < tree->topLevelItemCount(); ++i) {
        auto* item = tree->topLevelItem(i);
        const QString id = item->data(0, Qt::UserRole).toString();
        if (id.isEmpty()) { continue; }
        tree->setCurrentItem(item);
        QTest::qWait(25);
        require(item->checkState(0) == Qt::Unchecked, "preview enabled an operator");
        if (id == "rotate") {
            auto* editor = tree->itemWidget(item->child(0), 0);
            require(editor && editor->isVisible(), "rotation controls did not expand");
            const auto boxes = editor->findChildren<QDoubleSpinBox*>("rotation_ranges");
            require(boxes.size() == 2, "single-interval editor lost an endpoint");
            boxes.back()->setValue(25);
            const QImage before = canvas->grab().toImage();
            boxes.back()->setValue(40);
            require(canvas->grab().toImage() != before && dialog.value().rotation_ranges.size() == 1 &&
                    dialog.value().rotation_ranges.front().high == 40, "range preview did not follow its endpoint");
            QTest::mouseClick(canvas, Qt::LeftButton, {}, QPoint(canvas->width() / 4, canvas->height() / 2));
            require(dialog.value().rotation_ranges.front().high == 40, "image comparison altered the draft");
        }
    }
    dialog.reject();
    require(settings.rotation_ranges[1].high == 30, "cancel modified the original configuration");
}

void change_language(studio::MainWindow& window, const char* language) {
    QMenu* menu = window.findChild<QMenu*>("preferencesLanguageMenu");
    require(menu, "language menu is missing");
    QAction* choice = nullptr;
    for (QAction* action : menu->actions()) {
        if (action->data().toString() == language) {
            choice = action;
            break;
        }
    }
    require(choice, "language choice was unavailable");
    bool notice = false;
    QTimer driver;
    QObject::connect(&driver, &QTimer::timeout, [&] {
        if (QMessageBox* message = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
            notice = true;
            message->accept();
        }
    });
    driver.start(5);
    choice->trigger();
    driver.stop();
    require(notice, "language restart notice was not shown");
}

void module_command_boundaries(studio::MainWindow& window, const QString& project_file) {
    studio::ProjectModule* project = nullptr;
    studio::WorkflowModule* workflow = nullptr;
    for (auto* child : window.children()) {
        if (auto* module = dynamic_cast<studio::ProjectModule*>(child)) project = module;
        if (auto* module = dynamic_cast<studio::WorkflowModule*>(child)) workflow = module;
    }
    require(project && workflow, "built-in modules are missing");
    auto* home = window.findChild<studio::ProjectHome*>("projectHome");
    auto* tabs = window.findChild<QTabBar*>("workflowTabs");
    auto* add = window.findChild<QPushButton*>("addWorkflowTabButton");
    auto* view = window.findChild<QGraphicsView*>("workflowView");
    auto* scene = view ? dynamic_cast<studio::WorkflowScene*>(view->scene()) : nullptr;
    auto* run = window.findChild<QAction*>("openTaskAction");
    auto* remove = window.findChild<QAction*>("deleteAction");
    auto* edit = window.findChild<QMenu*>("editMenu");
    auto* save = window.findChild<QAction*>("saveProjectAction");
    auto* recent = window.findChild<QMenu*>("recentProjectsMenu");
    require(home && tabs && add && scene && run && remove && edit && save && recent, "module contributions are missing");
    auto* grid = window.findChild<QToolButton*>("workflowGridButton");
    auto* fit = window.findChild<QToolButton*>("workflowFitButton");
    auto* status = window.findChild<QLabel*>("workflowStatusContext");
    require(grid && fit && status && !grid->icon().isNull() && !fit->icon().isNull() &&
            !grid->accessibleName().isEmpty() && !fit->accessibleName().isEmpty(),
            "canvas controls are missing accessible icons");
    grid->setChecked(!grid->isChecked());
    require(scene->grid_visible() == grid->isChecked(), "grid control did not update the canvas");

    QTimer::singleShot(0, [] {
        if (auto* dialog = qobject_cast<QInputDialog*>(QApplication::activeModalWidget())) {
            dialog->setTextValue("Second workflow");
            dialog->accept();
        }
    });
    add->click();
    require(tabs->count() == 2 && tabs->currentIndex() == 1, "adding a workflow did not bind its tab");
    const QString validation_message = status->text();
    workflow->refreshProjectUi();
    require(!validation_message.isEmpty() && status->text() == validation_message && !run->isEnabled(),
            "workflow refresh hid the validation problem");
    auto* graph = scene->model();
    const int source = graph->add_node(studio::NodeKind::DatasetInput);
    const QString dataset_directory = QDir(QFileInfo(project_file).absolutePath()).filePath("dataset");
    require(QDir().mkpath(dataset_directory), "cannot create workflow dataset fixture");
    std::get<studio::DatasetConfig>(graph->node(source).config).directory =
        dataset_directory.toStdString();
    const int task = graph->add_task_node({"cls"});
    graph->connect(source, 0, task, 0);
    scene->rebuild();
    scene->model_changed();
    require(window.windowTitle().endsWith(" *") && tabs->tabText(1).endsWith(" *"),
            "topology change did not mark the workflow as unsaved");
    require(run->isEnabled(), "valid workflow cannot open its task");
    require(!remove->isEnabled(), "delete is available without a selection");
    for (auto* item : scene->items()) {
        if (item->data(0).toInt() == task) { item->setSelected(true); break; }
    }
    require(remove->isEnabled(), "delete did not follow the node selection");
    scene->clearSelection();
    require(!remove->isEnabled(), "delete stayed enabled after clearing the selection");
    scene->node_activated(task);
    require(!run->isVisible() && !remove->isVisible() && !edit->isEnabled(), "workflow commands remained available in the node workspace");
    workflow->showWorkflowWorkspace();
    require(run->isVisible() && remove->isVisible() && edit->isEnabled(), "workflow commands did not return with the canvas");
    int dialogs_seen = 0;
    QTimer dialogs;
    QObject::connect(&dialogs, &QTimer::timeout, [&] {
        if (auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget())) {
            ++dialogs_seen;
            dialog->reject();
        }
    });
    dialogs.start(5);
    save->trigger();
    dialogs.stop();
    require(dialogs_seen == 0 && !window.windowTitle().endsWith(" *"), "workflow fixture could not be saved");
    studio::ProjectManager saved;
    saved.open_project(project_file);
    require(saved.workflows().size() == 2 && saved.workflows()[1].document.graph.nodes().size() == 2,
            "saved project lost the workflow fixture");

    studio::NodeItem* task_item = nullptr;
    for (QGraphicsItem* item : scene->items()) {
        if (item->data(0).toInt() == task) {
            task_item = dynamic_cast<studio::NodeItem*>(item);
            if (task_item) {
                break;
            }
        }
    }
    require(task_item, "task node is missing from the canvas");
    view->ensureVisible(task_item);
    QApplication::processEvents();
    const QPointF original_position = task_item->pos();
    const std::vector<studio::Connection> original_connections = graph->connections();
    const QPoint start = view->mapFromScene(task_item->mapToScene(QPointF(70, 16)));
    const QPoint end = start + QPoint(60, 45);
    QTest::mousePress(view->viewport(), Qt::LeftButton, Qt::NoModifier, start);
    QMouseEvent drag(QEvent::MouseMove, QPointF(end), QPointF(view->viewport()->mapToGlobal(end)),
                     Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(view->viewport(), &drag);
    QTest::mouseRelease(view->viewport(), Qt::LeftButton, Qt::NoModifier, end);
    require(task_item->pos() != original_position, "dragging the task node did not move it");
    require(graph->connections() == original_connections, "moving a node changed the workflow topology");
    require(!window.windowTitle().endsWith(" *") && !tabs->tabText(1).endsWith(" *"),
            "moving a node marked the workflow as unsaved");
    const QPointF moved_position = task_item->pos();
    dialogs.start(5);
    save->trigger();
    dialogs.stop();
    require(dialogs_seen == 0, "manual save after moving a node failed");
    saved.open_project(project_file);
    require(saved.workflows()[1].document.positions.at(task) == moved_position,
            "manual save did not persist the moved node position");

    QSpinBox* batch = window.findChild<QSpinBox*>("propertiesTrainingBatchSize");
    require(batch, "task properties are missing after selecting the node");
    batch->setValue(batch->value() + 1);
    require(window.windowTitle().endsWith(" *") && tabs->tabText(1).endsWith(" *"),
            "changing a task parameter did not mark the workflow as unsaved");
    dialogs.start(5);
    save->trigger();
    dialogs.stop();
    require(dialogs_seen == 0 && !window.windowTitle().endsWith(" *"),
            "task parameter change could not be saved");
    const QString title = window.windowTitle();

    const auto project_busy = project->busy;
    const auto workflow_busy = workflow->busy;
    project->busy = workflow->busy = [] { return true; };
    project->set_editing_enabled(false);
    workflow->setEditingEnabled(false);
    project->refresh();
    project->updateRecentProjects();
    workflow->refreshValidation();
    workflow->refreshProjectUi();
    require(!home->isEnabled() && !recent->isEnabled() && !save->isEnabled() &&
            !add->isEnabled() && !view->isEnabled() && !run->isEnabled(),
            "module refresh unlocked commands during execution");

    dialogs.start(5);
    home->create_project();
    home->open_project();
    home->open_recent(project_file);
    home->delete_project(project_file);
    require(!recent->actions().isEmpty(), "recent project fixture is missing");
    recent->actions().front()->trigger();
    tabs->setCurrentIndex(0);
    QMetaObject::invokeMethod(tabs, "tabCloseRequested", Qt::DirectConnection, Q_ARG(int, 0));
    QMetaObject::invokeMethod(tabs, "tabBarDoubleClicked", Qt::DirectConnection, Q_ARG(int, 0));
    dialogs.stop();
    require(dialogs_seen == 0 && QFile::exists(project_file) && tabs->count() == 2 &&
            tabs->currentIndex() == 1 && scene->model() == graph && window.windowTitle() == title,
            "a direct module request bypassed the execution lock");

    project->busy = project_busy;
    workflow->busy = workflow_busy;
    project->refresh();
    workflow->setEditingEnabled(true);
    workflow->refreshValidation();
    require(home->isEnabled() && recent->isEnabled() && add->isEnabled() && run->isEnabled(),
            "commands did not recover after execution");
    tabs->setCurrentIndex(0);
    require(scene->model() != graph, "workflow tab did not rebind the canvas");
    QTimer::singleShot(0, [] {
        if (auto* dialog = qobject_cast<QInputDialog*>(QApplication::activeModalWidget())) {
            dialog->setTextValue("Renamed workflow");
            dialog->accept();
        }
    });
    QMetaObject::invokeMethod(tabs, "tabBarDoubleClicked", Qt::DirectConnection, Q_ARG(int, 1));
    require(tabs->currentIndex() == 1 && tabs->tabText(1).startsWith("Renamed workflow"),
            "renaming an inactive tab did not activate its workflow");
    QTimer::singleShot(0, [] {
        if (auto* message = qobject_cast<QMessageBox*>(QApplication::activeModalWidget()))
            message->button(QMessageBox::Yes)->click();
    });
    QMetaObject::invokeMethod(tabs, "tabCloseRequested", Qt::DirectConnection, Q_ARG(int, 1));
    require(tabs->count() == 1 && tabs->currentIndex() == 0, "closing a workflow left stale tabs");
    dialogs.start(5);
    save->trigger();
    dialogs.stop();
    require(dialogs_seen == 0 && !window.windowTitle().endsWith(" *"), "workflow close could not be saved");
    saved.open_project(project_file);
    require(saved.workflows().size() == 1, "closed workflow remained in the saved project");
}

} // namespace

int main(int argc, char** argv) try {
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    QApplication app(argc, argv);
    QTemporaryDir settings_directory;
    require(settings_directory.isValid(), "could not create test settings directory");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settings_directory.path());

    {
        studio::MainWindow window;
        window.resize(1280, 800);
        window.show();
        app.processEvents();
        check_augmentation_preview();
        require(!window.windowIcon().pixmap(32, 32).isNull(), "window icon cannot be rendered");
        auto* activity = window.findChild<QAction*>("activityLogAction");
        auto* activity_dialog = window.findChild<QDialog*>("activityLogDialog");
        require(activity && activity_dialog && !activity_dialog->isVisible(), "log viewer is not available on demand");
        activity->trigger();
        require(activity_dialog->isVisible(), "activity log did not open in a separate window");
        activity_dialog->hide();
        require(window.findChild<QPushButton*>("homeNewProjectButton") &&
                window.findChild<QPushButton*>("homeOpenProjectButton"), "home project actions are missing");
        auto* file_menu = window.findChild<QMenu*>("fileMenu");
        require(file_menu, "file menu is missing");
        for (const char* name : {"newProjectAction", "openProjectAction", "saveProjectAction", "saveProjectAsAction"}) {
            auto* action = window.findChild<QAction*>(name);
            require(action && file_menu->actions().contains(action), "project action is missing from file menu");
        }
        require(!window.findChild<QAction*>("saveProjectAction")->isEnabled() &&
                !window.findChild<QAction*>("saveProjectAsAction")->isEnabled(), "empty project can be saved");

        bool new_dialog_seen = false;
        QTimer::singleShot(0, [&] {
            auto* dialog = qobject_cast<studio::NewProjectDialog*>(QApplication::activeModalWidget());
            if (dialog) { new_dialog_seen = true; dialog->reject(); }
        });
        window.findChild<QPushButton*>("homeNewProjectButton")->click();
        require(new_dialog_seen, "new project card did not open the project dialog");
        bool open_dialog_seen = false;
        QTimer::singleShot(0, [&] {
            auto* dialog = qobject_cast<QFileDialog*>(QApplication::activeModalWidget());
            if (dialog) { open_dialog_seen = true; dialog->reject(); }
        });
        window.findChild<QPushButton*>("homeOpenProjectButton")->click();
        require(open_dialog_seen, "open project card did not open the file dialog");

        studio::ProjectManager demo;
        demo.new_project("Vision Demo");
        demo.save_project(settings_directory.filePath("Vision Demo"));
        studio::RecentProjectStore().add(demo.project_file());
        auto* home = window.findChild<studio::ProjectHome*>("projectHome");
        require(home, "home page is missing");
        home->refresh_recent_projects();
        auto* recent = home->findChild<QTableWidget*>("recentProjectsTable");
        require(recent && recent->rowCount() == 1 && recent->item(0, 1), "recent project was not displayed");
        app.processEvents();
        const QPoint recent_position = recent->visualItemRect(recent->item(0, 1)).center();
        QTest::mouseClick(recent->viewport(), Qt::LeftButton, Qt::NoModifier, recent_position);
        QTest::mouseDClick(recent->viewport(), Qt::LeftButton, Qt::NoModifier, recent_position);
        require(window.windowTitle().startsWith("Vision Demo - ") &&
                window.findChild<QAction*>("saveProjectAction")->isEnabled(), "recent project did not open");
        module_command_boundaries(window, demo.project_file());
        window.findChild<QAction*>("closeProjectAction")->trigger();
        studio::RecentProjectStore().remove(demo.project_file());
        home->refresh_recent_projects();

        change_language(window, "zh_CN");
        require(studio::ui_language() == "zh_CN",
                "language choice was not saved");
        auto* shortcut = window.findChild<QComboBox*>("homeLanguageSelector");
        require(shortcut && shortcut->currentData() == "zh_CN", "language shortcut was not synchronized");
        QTimer::singleShot(0, [] {
            if (auto* message = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) message->accept();
        });
        shortcut->setCurrentIndex(shortcut->findData("en"));
        require(studio::ui_language() == "en",
                "language shortcut did not save the choice");
        change_language(window, "zh_CN");
    }

    QTranslator qt_translator;
    QTranslator studio_translator;
    studio::install_ui_language(app, qt_translator, studio_translator);
    {
        studio::MainWindow window;
        window.resize(1280, 800);
        window.show();
        app.processEvents();
        auto* file_menu = window.findChild<QMenu*>("fileMenu");
        require(!studio_translator.isEmpty(), "saved language catalog was not loaded");
        require(file_menu && file_menu->title() != "File", "saved language was not applied to the menu");
        studio::NewProjectDialog new_project;
        require(!new_project.windowTitle().isEmpty() &&
                new_project.windowTitle() != "New Project", "project dialog was not translated");
    }
    {
        studio::MainWindow window;
        window.show();
        auto* menu = window.menuBar()->addMenu("Test extension");
        auto* page = new QWidget;
        window.mount_page(page);
        auto* dock = window.mount_dock("Test panel", "testExtensionDock", new QWidget, Qt::RightDockWidgetArea);
        QPointer<QAction> command;
        {
            QObject module;
            command = new QAction("Show test page", &module);
            menu->addAction(command);
            QObject::connect(command, &QAction::triggered, &module, [&] {
                window.show_task(page);
                dock->show();
            });
            command->trigger();
            app.processEvents();
            require(window.is_current_page(page) && dock->isVisible(), "extension could not mount its page and panel");
            dock->toggleViewAction()->trigger();
            require(!dock->isVisible(), "extension panel visibility could not be toggled");
        }
        require(command.isNull() && menu->actions().isEmpty(), "module action outlived its owner");
    }
    std::cout << "Shell and language checks passed\n";
    return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
