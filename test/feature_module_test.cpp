#include "common/diagnostics/exception.h"
#include "modules/diagnostics/activity_log.h"
#include "modules/execution/application/execution_module.h"
#include "modules/execution/integration/training_job.h"
#include "modules/model_management/application/model_actions.h"
#include "modules/task/ui/models/project_model_browser.h"
#include "modules/workflow/ui/node_workspace.h"
#include "modules/project/application/project_manager.h"
#include "modules/settings/ui/settings_module.h"
#include "modules/task/application/task_workspace_service.h"
#include "modules/task/application/task_launch_requests.h"
#include "modules/task/ui/pages/training_workspace.h"
#include "modules/settings/application/ui_language.h"

#include <checkpoint/checkpoint_catalog.h>
#include <common/exception/exception.h>

#include <QAction>
#include <QAbstractButton>
#include <QApplication>
#include <QComboBox>
#include <QCheckBox>
#include <QContextMenuEvent>
#include <QDialog>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QImage>
#include <QInputDialog>
#include <QLineEdit>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QSpinBox>
#include <QScrollArea>
#include <QScrollBar>
#include <QSettings>
#include <QStringList>
#include <QStyle>
#include <QStyleOptionViewItem>
#include <QTemporaryDir>
#include <QTimer>
#include <QToolBar>
#include <QToolButton>
#include <QTableWidget>
#include <QTreeWidget>
#include <QWidget>
#include <iostream>
#include <stdexcept>
#include <ATen/Parallel.h>
#include <training/training_service.h>

namespace {
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }

void error_identity_contract() {
    const auto studio_code = studio::ErrorCode::ProjectWriteFailed;
    const std::int32_t numeric_code = static_cast<std::int32_t>(studio_code);
    const auto overlapping_core_code = static_cast<jocelin::exception::ErrorCode>(numeric_code);
    const QString diagnostic = QString::fromUtf8("原始诊断\nsecond line");

    std::optional<studio::ErrorInfo> core_error;
    try {
        throw jocelin::exception::Exception(overlapping_core_code, diagnostic.toStdString());
    } catch (...) {
        core_error = studio::describe_current_error(studio::ErrorDomain::Studio, "fallback");
    }
    const studio::ErrorInfo studio_error = studio::describe_error(studio::Exception(studio_code, diagnostic));
    require(core_error && core_error->domain == studio::ErrorDomain::Core && core_error->code == numeric_code &&
            core_error->diagnostic == diagnostic && core_error->log_text() == "[Core:2000] " + diagnostic &&
            studio_error.domain == studio::ErrorDomain::Studio && studio_error.code == numeric_code &&
            studio_error.diagnostic == diagnostic && studio_error.log_text() == "[Studio:2000] " + diagnostic,
            "error propagation renumbered a code, merged overlapping domains or altered the diagnostic");

    const studio::ErrorInfo legacy = studio::describe_error(std::runtime_error(""), studio::ErrorDomain::Core);
    require(legacy.domain == studio::ErrorDomain::Core && !legacy.code && legacy.diagnostic.isEmpty(),
            "uncoded errors must retain their source and diagnostic");
}

void activity_log_contract(QWidget& host, const QString& root) {
    QString path;
    {
        studio::ActivityLog log(&host);
        QMenu menu;
        log.mount(menu);
        path = log.file_path();
        require(QFileInfo(path).absolutePath() ==
                    QDir(QCoreApplication::applicationDirPath()).filePath("logs"),
                "activity log was not placed beside the executable");
        log.append_log(QString::fromUtf8("File-backed diagnostic 日志"));
        require(!log.isVisible(), "appending a log opened a UI panel");
        QFile file(path);
        require(file.open(QIODevice::ReadOnly) && file.readAll().contains("File-backed diagnostic"),
                "activity log was not flushed to disk");
        require(menu.actions().size() == 1, "activity log action was not contributed");
        menu.actions().front()->trigger();
        auto* content = log.findChild<QPlainTextEdit*>("activityLogContent");
        require(log.isVisible() && content && content->isReadOnly() &&
                content->toPlainText().contains(QString::fromUtf8("日志")),
                "activity log popup did not read its UTF-8 file");
        log.hide();
        const QString run_directory = QDir(root).filePath("runs/run_1");
        require(QDir().mkpath(run_directory), "cannot create training log fixture");
        QFile run(QDir(run_directory).filePath("training.log"));
        require(run.open(QIODevice::WriteOnly), "cannot write training log fixture");
        run.write("Saved training diagnostic\n");
        run.close();
        log.show_run(root, "run_1");
        require(log.isVisible() && content->toPlainText().contains("Saved training diagnostic"),
                "saved training log did not open in the popup");
        log.hide();
    }
    require(QFile::exists(path), "closing the popup deleted the persistent log");
    require(QFile::remove(path), "cannot clean up the test session log");
}

void training_device_fallback_contract(const studio::TaskWorkspaceService& service, const QString& directory) {
    const jocelin::config::Device unavailable_gpu{jocelin::config::DeviceType::Gpu, 999, "cuda:999"};
    auto request = service.build_training_request(
        unavailable_gpu, {jocelin::config::WeightMode::RandomInitialization, {}});
    request.config.model_save_dir = directory.toStdString();
    request.config.num_epochs = 1;
    request.config.batch_size = 8;
    request.config.save_interval = 50;

    QEventLoop finished;
    QStringList warnings;
    QStringList messages;
    bool completed = false;
    studio::TrainingJob job;
    job.warning = [&](const QString& warning) { warnings.push_back(warning); };
    job.log = [&](const QString& message) { messages.push_back(message); };
    job.completed = [&](const studio::TrainingOutcome& result) {
        completed = !result.error && !result.stopped && result.epoch == result.total_epochs;
        finished.quit();
    };

    job.start(request, request.config.num_epochs);
    finished.exec();

    require(completed, "Qt training job did not complete with CPU fallback");
    require(warnings.size() == 1 && warnings.front().contains("cuda:999 -> cpu"),
            "Qt training job must warn only for the device adjustment");
    require(messages.filter("Training device fallback: cuda:999 -> cpu").size() == 1 &&
            messages.filter("adjusted batch_size: ").size() == 1,
            "Qt training job did not deliver the device and batch adjustment logs");

    require(!QFileInfo::exists(QDir(directory).filePath("last.pt")) &&
                !QFileInfo::exists(QDir(directory).filePath("best.pt")),
            "an interval beyond the last epoch triggered a periodic save");
    request.config.save_interval = 1;
    const QDir blocked(QDir(directory).filePath("save-failure"));
    require(QDir().mkpath(blocked.filePath("last.pt")), "cannot make the checkpoint destination unavailable");
    request.config.model_save_dir = blocked.path().toStdString();
    request.config.device = jocelin::config::cpu_device();
    int epoch = 0;
    bool save_failure_reported = false;
    job.progress = [&](const studio::TrainingProgress& progress) {
        epoch = progress.epoch;
    };
    job.completed = [&](const studio::TrainingOutcome& result) {
        save_failure_reported = result.error && result.error->domain == studio::ErrorDomain::Core &&
            result.epoch == 1 && result.last_model_path.empty() && !result.best_model_path.empty();
        finished.quit();
    };
    job.start(request, request.config.num_epochs);
    finished.exec();
    require(epoch == 1 && save_failure_reported && messages.filter("Saving last.pt at epoch 1 failed").size() == 1 &&
                blocked.exists(QString::fromLatin1(jocelin::training::training_history_filename)) &&
                !blocked.exists("last.pt.tmp"),
            "Qt did not deliver epoch results independently of a failed checkpoint save");
}

void execution_failure_contract(studio::ProjectManager& project, studio::NodeWorkspace& workspace,
                                int node, const studio::ProjectModel& model, QWidget& host) {
    auto& graph = project.active_workflow().document.graph;
    const QString image_path = QDir(project.root_directory()).filePath("input.png");
    QImage image(16, 16, QImage::Format_RGB888);
    image.fill(Qt::white);
    require(image.save(image_path), "cannot create execution input");
    const int source = graph.add_node(studio::NodeKind::DatasetInput);
    std::get<studio::DatasetConfig>(graph.node(source).config).items = {
        {image_path.toStdString(), {}, true, "sample"}};
    project.active_workflow().document.positions[source] = {-200, 0};
    graph.connect(source, 0, node, 0);
    project.mark_active_dirty();
    project.save_project();
    const auto previous_status = studio::TaskWorkspaceService(graph, node).task().runtime.inference_status;

    studio::ExecutionModule execution(project, workspace, &host);
    QEventLoop completion;
    bool startup_locked = false;
    bool finished_unlocked = false;
    bool failed = false;
    QString runtime_state;
    int unlocks = 0;
    int notifications = 0;
    execution.editing_changed = [&](bool enabled) {
        if (enabled) {
            ++unlocks;
            finished_unlocked = !execution.is_running();
        } else {
            startup_locked = execution.is_running();
            // A second module command must be rejected before inspecting its target.
            execution.start_training(0);
        }
    };
    execution.log = [&](const QString& text) { failed = failed || text.startsWith("Inference failed: [Core] "); };
    execution.status = [](const QString&, int) {};
    execution.show_log = [] {};
    execution.runtime_status = [&](const QString&, const char* state) { runtime_state = state; };
    execution.changed = [&] { ++notifications; completion.quit(); };
    QTimer dialogs;
    int unexpected_dialogs = 0;
    QObject::connect(&dialogs, &QTimer::timeout, [&] {
        if (auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget())) {
            ++unexpected_dialogs;
            dialog->reject();
        }
    });
    dialogs.start(5);
    studio::InferenceLaunchRequest launch;
    launch.model_id = QString::fromStdString(model.id);
    launch.weight_id = QString::fromStdString(model.weights.front().id);
    launch.device = jocelin::config::cpu_device();
    execution.start_inference(node, launch);
    require(startup_locked && execution.is_running(), "execution unlocked before its Job started");
    completion.exec();
    dialogs.stop();
    require(failed && finished_unlocked && !execution.is_running() && unlocks == 1 &&
            notifications == 1 && unexpected_dialogs == 0 && runtime_state == "error" &&
            studio::TaskWorkspaceService(graph, node).task().runtime.inference_status == previous_status,
            "failed execution did not restore its module boundary exactly once");
}
}

int main(int argc, char** argv) try {
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    QApplication app(argc, argv);
    QTemporaryDir temporary;
    require(temporary.isValid(), "cannot create module fixture");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, temporary.path());
    QWidget host;
    error_identity_contract();
    activity_log_contract(host, temporary.path());
    QMenu menu;
    QToolBar toolbar;
    studio::SettingsModule settings(&host);
    settings.mount(menu, toolbar);
    require(menu.actions().size() == 1 && menu.actions().front()->menu(),
            "settings did not contribute its preferences menu");

    studio::ProjectManager project;
    project.new_project("Module test");
    const int node = project.active_workflow().document.graph.add_task_node({"sg"});
    project.active_workflow().document.positions[node] = {0, 0};
    project.save_project(temporary.filePath("Project"));
    studio::NodeWorkspace workspace(&host);
    studio::ModelActions models(project, &host);
    int changes = 0;
    models.models_changed = [&] { ++changes; };
    models.log = [](const QString&) {};
    models.status = [](const QString&, int) {};
    models.mount(workspace);
    bool import_cancelled = false;
    QTimer::singleShot(0, [&] {
        if (auto* dialog = qobject_cast<QFileDialog*>(QApplication::activeModalWidget())) {
            import_cancelled = true; dialog->reject();
        }
    });
    workspace.import_model_requested(node);
    require(import_cancelled && changes == 0 && !project.is_dirty(), "cancelled standalone model import changed the project");
    workspace.delete_models_requested(node, {});
    require(changes == 0, "empty model deletion changed the project");

    const auto invalid_manifest = temporary.filePath("invalid.json");
    QFile invalid(invalid_manifest);
    require(invalid.open(QIODevice::WriteOnly), "cannot write invalid manifest fixture");
    invalid.write("[]");
    invalid.close();
    bool rejected = false;
    QTimer import_dialogs;
    QObject::connect(&import_dialogs, &QTimer::timeout, [&] {
        if (auto* dialog = qobject_cast<QFileDialog*>(QApplication::activeModalWidget())) {
            dialog->findChild<QLineEdit*>("fileNameEdit")->setText(invalid_manifest);
            QMetaObject::invokeMethod(dialog, "accept", Qt::QueuedConnection);
        } else if (auto* message = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
            rejected = message->text().contains("JSON object");
            message->accept();
        }
    });
    import_dialogs.start(20);
    workspace.import_model_requested(node);
    import_dialogs.stop();
    require(rejected && changes == 0 && !project.is_dirty(), "invalid model import changed the project");

    studio::TaskWorkspaceService service(project.active_workflow().document.graph, node);
    service.add_class("foreground");
    studio::ProjectModel model;
    model.name = "Export fixture";
    model.task = jocelin::config::ToolType::Sg;
    model.model_index = 0;
    model.model_scale = jocelin::config::ModelScale::S;
    model.image_width = 256;
    model.image_height = 256;
    model.classes = service.training_classes();
    model.training_run_id = "export_fixture";
    const auto model_directory = QDir(project.node_models_directory(node)).filePath("export_fixture");
    require(QDir().mkpath(model_directory), "cannot create model fixture directory");
    model.asset_directory = model_directory.toStdString();
    const auto weight_path = QDir(model_directory).filePath("weights.pt");
    QFile weight_file(weight_path);
    require(weight_file.open(QIODevice::WriteOnly), "cannot write export weight fixture");
    weight_file.write("fixture bytes");
    weight_file.close();
    jocelin::model::ModelWeight weight;
    weight.id = "weights";
    weight.path = weight_path.toStdString();
    weight.created_at = "2026-10-29T00:00:00Z";
    model.created_at = weight.created_at;
    model.weights.push_back(weight);
    const auto added = service.add_model(model);
    project.mark_active_dirty();
    project.save_project();
    {
        studio::TrainingWorkspace training;
        studio::ProjectModel source = added;
        source.classes = service.training_classes();
        source.model_index = service.task().model_index;
        source.model_scale = jocelin::config::model_scale_from_string(service.task().model_scale);
        training.set_service(&service);
        training.set_models({source});
        training.resize(1280, 720);
        training.show();
        QApplication::processEvents();
        QTreeWidget* list = training.findChild<QTreeWidget*>("projectModelBrowserList");
        QTreeWidgetItem* item = list->topLevelItem(0);
        QStyleOptionViewItem option;
        option.initFrom(list);
        option.rect = list->visualItemRect(item);
        option.features = QStyleOptionViewItem::HasCheckIndicator;
        const QPoint position = list->style()->subElementRect(
            QStyle::SE_ItemViewItemCheckIndicator, &option, list).center();
        QMouseEvent press(QEvent::MouseButtonPress, position, Qt::LeftButton,
                          Qt::LeftButton, Qt::NoModifier);
        QMouseEvent release(QEvent::MouseButtonRelease, position, Qt::LeftButton,
                            Qt::NoButton, Qt::NoModifier);
        QApplication::sendEvent(list->viewport(), &press);
        QApplication::sendEvent(list->viewport(), &release);
        require(item->checkState(0) == Qt::Checked,
                "completed model checkbox did not accept a mouse click");
        studio::TrainingLaunchRequest launch;
        training.start_requested = [&](const studio::TrainingLaunchRequest& request) { launch = request; };
        training.request_start();
        require(launch.mode == "inherit" && launch.model_id == QString::fromStdString(source.id),
                "checked compatible model did not launch inheritance");
        item->setCheckState(0, Qt::Unchecked);
        QWidget* training_cell = list->itemWidget(item, 1);
        QCheckBox* weight_check = training_cell
            ? training_cell->findChild<QCheckBox*>("projectModelWeightDeleteCheckBox") : nullptr;
        require(weight_check, "training weight checkbox missing");
        weight_check->click();
        launch = {};
        training.request_start();
        require(launch.mode == "inherit" && launch.model_id == QString::fromStdString(source.id),
                "checking only the LibTorch training weight did not launch inheritance");
        weight_check->click();
        training.request_start();
        require(launch.mode.isEmpty() && launch.model_id.isEmpty(),
                "unchecking the training weight retained the source");
        QCheckBox* select_all = training.findChild<QCheckBox*>("projectModelSelectAllCheckBox");
        require(select_all, "training model select all missing");
        select_all->click();
        require(item->checkState(0) == Qt::Unchecked, "bulk deletion selected a training source");
        select_all->click();
        jocelin::model::ModelWeight inference = source.weights.front();
        inference.id = "inference_only";
        inference.role = jocelin::model::WeightRole::Inference;
        source.weights.push_back(inference);
        training.set_models({source});
        item = list->topLevelItem(0);
        training_cell = list->itemWidget(item, 1);
        QComboBox* branch = training_cell ? training_cell->findChild<QComboBox*>("projectModelWeightBranch") : nullptr;
        require(branch && branch->count() == 2, "training weight branches missing");
        for (int index : {0, 1}) {
            branch->setCurrentIndex(index);
            QMetaObject::invokeMethod(branch, "activated", Qt::DirectConnection, Q_ARG(int, index));
            training.request_start();
            require((index == 0 ? launch.mode == "inherit" : launch.mode.isEmpty()), "wrong source after switching LibTorch branch");
        }
        source.weights.pop_back();
        source.creation_mode = jocelin::model::ModelCreationMode::Import;
        source.training_status = jocelin::model::ModelTrainingStatus::Imported;
        training.set_models({source});
        training_cell = list->itemWidget(list->topLevelItem(0), 1);
        weight_check = training_cell ? training_cell->findChild<QCheckBox*>("projectModelWeightDeleteCheckBox") : nullptr;
        require(weight_check, "imported training weight checkbox missing");
        weight_check->click();
        training.request_start();
        require(launch.mode == "transfer" && launch.model_id == QString::fromStdString(source.id),
                "imported model entered project-local inheritance");
        source.creation_mode = jocelin::model::ModelCreationMode::NewTraining;
        source.training_status = jocelin::model::ModelTrainingStatus::Completed;
        source.classes.pop_back();
        training.set_models({source});
        training.request_start();
        require(launch.mode == "transfer" && launch.model_id == QString::fromStdString(source.id),
                "checked model with a different class schema did not launch transfer");
        source.training_status = jocelin::model::ModelTrainingStatus::Stopped;
        training.set_models({source});
        list->topLevelItem(0)->setCheckState(0, Qt::Unchecked);
        QApplication::sendEvent(list->viewport(), &press);
        QApplication::sendEvent(list->viewport(), &release);
        require(list->topLevelItem(0)->checkState(0) == Qt::Checked,
                "stopped model checkbox did not accept a mouse click");
        launch = {};
        training.request_start();
        require(launch.mode == "transfer" && launch.model_id == QString::fromStdString(source.id),
                "stopped model with weights could not be selected for transfer");
        source.classes = service.training_classes();
        training.set_models({source});
        training.request_start();
        require(launch.mode == "inherit" && launch.model_id == QString::fromStdString(source.id),
                "stopped model with weights could not be selected for inheritance");
        source.weights.clear();
        training.set_models({source});
        require(!list->topLevelItem(0)->flags().testFlag(Qt::ItemIsUserCheckable),
                "stopped model without weights became a training source");

        QFile history(QDir(model_directory).filePath(jocelin::training::training_history_filename));
        require(history.open(QIODevice::WriteOnly), "cannot write training history fixture");
        const QByteArray csv = QByteArray(jocelin::training::training_history_header) +
            "\n1,1.2,,Mean IoU,0.3\n3,0.7,0.8,Mean IoU,\n";
        require(history.write(csv) == csv.size(), "cannot write training history rows");
        history.close();
        studio::ProjectModel without_history = source;
        without_history.id = "without_training_history";
        without_history.asset_directory = temporary.filePath("without-training-history").toStdString();
        training.set_models({source, without_history});
        QWidget* chart = training.findChild<QWidget*>("embeddedLossChart");
        require(chart && list->topLevelItemCount() == 2, "training history chart or model rows are missing");
        list->setCurrentItem(list->topLevelItem(1));
        const QImage empty_chart = chart->grab().toImage();
        list->setCurrentItem(list->topLevelItem(0));
        require(!empty_chart.isNull() && chart->grab().toImage() != empty_chart,
                "selecting a saved model did not render training history");
        list->setCurrentItem(list->topLevelItem(1));
        require(chart->grab().toImage() == empty_chart, "model selection retained a different model's history");

    }
    // Explicit Select all includes hidden branches and empty model rows;
    // checking every displayed branch individually must keep branch-only scope.
    {
        studio::ProjectModelBrowser browser;
        studio::ProjectModel multiple = added;
        jocelin::model::ModelWeight alternate = multiple.weights.front();
        alternate.id = "alternate";
        multiple.weights.push_back(alternate);
        studio::ProjectModel empty = added;
        empty.id = "empty_model";
        empty.weights.clear();
        browser.set_models({multiple, empty});
        browser.resize(800, 400);
        browser.show();
        QApplication::processEvents();
        QTreeWidget* list = browser.findChild<QTreeWidget*>("projectModelBrowserList");
        QToolButton* detail_button = browser.findChild<QToolButton*>("projectModelDetailsButton");
        QScrollArea* detail_scroll = browser.findChild<QScrollArea*>("projectModelDetailScroll");
        require(list && detail_button && detail_scroll && detail_scroll->isHidden(),
                "model details did not start collapsed");
        browser.resize(420, 210);
        detail_button->click();
        QApplication::processEvents();
        QScrollBar* detail_bar = detail_scroll->verticalScrollBar();
        require(detail_button->isChecked() && detail_scroll->isVisible() && detail_bar->maximum() > 0,
                "model details did not open with vertical scrolling in a short pane");
        const QList<QLabel*> detail_fields = detail_scroll->widget()->findChildren<QLabel*>();
        require(!detail_fields.isEmpty(), "model details did not contain fields");
        for (QLabel* field : detail_fields) {
            const int required_height = field->hasHeightForWidth()
                ? field->heightForWidth(field->width()) : field->minimumSizeHint().height();
            require(field->height() >= required_height, "model details clipped a field");
        }
        detail_bar->setValue(detail_bar->maximum());
        QLabel* last_field = detail_fields.back();
        const QPoint last_field_bottom = last_field->mapTo(detail_scroll->viewport(), last_field->rect().bottomLeft());
        require(detail_scroll->viewport()->rect().contains(last_field_bottom),
                "the last model detail could not be reached by scrolling");
        detail_button->click();
        require(!detail_button->isChecked() && detail_scroll->isHidden(), "eye button did not close model details");
        list->itemDoubleClicked(list->topLevelItem(0), 0);
        require(detail_button->isChecked() && detail_scroll->isVisible(), "double-click did not open model details");
        list->itemDoubleClicked(list->topLevelItem(0), 0);
        require(!detail_button->isChecked() && detail_scroll->isHidden(), "double-click did not close model details");
        browser.resize(800, 400);
        QApplication::processEvents();
        QAction* remove_row = browser.findChild<QAction*>("projectModelDeleteRowAction");
        QAction* menu_action = remove_row;
        QStringList removed_rows;
        browser.delete_models_requested = [&](const QStringList& ids) { removed_rows = ids; };
        bool menu_opened = false;
        QTimer close_menu;
        QObject::connect(&close_menu, &QTimer::timeout, [&] {
            QMenu* popup = qobject_cast<QMenu*>(QApplication::activePopupWidget());
            if (popup) {
                menu_opened = true;
                menu_action->trigger();
                popup->close();
            }
        });
        for (int row = 0; row < 2; ++row) {
            menu_opened = false;
            const QPoint row_position(40, list->visualItemRect(list->topLevelItem(row)).center().y());
            QContextMenuEvent context(QContextMenuEvent::Mouse, row_position,
                                     list->viewport()->mapToGlobal(row_position));
            close_menu.start(5);
            QApplication::sendEvent(list->viewport(), &context);
            close_menu.stop();
            require(menu_opened && removed_rows == QStringList{row == 0
                        ? QString::fromStdString(multiple.id) : QStringLiteral("empty_model")},
                    "right click did not offer deletion of the clicked model row");
        }
        QWidget* cell = list->itemWidget(list->topLevelItem(0), 1);
        QComboBox* branch = cell->findChild<QComboBox*>("projectModelWeightBranch");
        branch->setCurrentIndex(1);
        QMetaObject::invokeMethod(branch, "activated", Qt::DirectConnection, Q_ARG(int, 1));
        menu_action = browser.findChild<QAction*>("projectModelDeleteCellAction");
        QStringList removed_weight;
        browser.delete_model_weight_requested = [&](const QString& model_id, const QString& weight_id) {
            removed_weight = QStringList{model_id, weight_id};
        };
        for (QWidget* content : {cell, static_cast<QWidget*>(branch)}) {
            menu_opened = false;
            const QPoint position = content->rect().center();
            QContextMenuEvent context(QContextMenuEvent::Mouse, position, content->mapToGlobal(position));
            close_menu.start(5);
            QApplication::sendEvent(content, &context);
            close_menu.stop();
            require(menu_opened && removed_weight == QStringList{QString::fromStdString(multiple.id), "alternate"},
                    "right click did not target the displayed weight branch");
        }
        QCheckBox* select_all = browser.findChild<QCheckBox*>("projectModelSelectAllCheckBox");
        QAction* remove = browser.findChild<QAction*>("projectModelDeleteAction");
        int branch_deletions = 0;
        int model_clears = 0;
        browser.delete_model_weights_requested = [&](const studio::ModelWeightSelection& weights) {
            branch_deletions = static_cast<int>(weights.size());
        };
        browser.clear_models_requested = [&] { ++model_clears; };
        for (QCheckBox* target : browser.findChildren<QCheckBox*>("projectModelWeightDeleteCheckBox")) {
            target->setChecked(true);
        }
        remove->trigger();
        require(branch_deletions == 1 && model_clears == 0,
                "checking branches escalated into model deletion");
        browser.set_models({multiple, empty});
        select_all->click();
        remove->trigger();
        require(model_clears == 1 && branch_deletions == 1,
                "Select all did not clear complete models");
        browser.set_models({empty});
        require(select_all->isEnabled(), "empty model rows cannot be selected for deletion");
        select_all->click();
        remove->trigger();
        require(model_clears == 2, "Select all retained empty model rows");
        browser.set_models({});
        require(!remove->isEnabled() && !select_all->isEnabled(),
                "model deletion selection survived an empty list");

        browser.set_branch_check_selection();
        browser.set_models({multiple, empty});
        studio::ModelWeightSelection removed_branches;
        browser.delete_model_weights_requested = [&](const studio::ModelWeightSelection& weights) {
            removed_branches = weights;
        };
        QTreeWidgetItem* model_row = list->topLevelItem(0);
        cell = list->itemWidget(model_row, 1);
        branch = cell->findChild<QComboBox*>("projectModelWeightBranch");
        QCheckBox* target = cell->findChild<QCheckBox*>("projectModelWeightDeleteCheckBox");
        require(branch && target, "Inference branch controls are missing");
        const QString selected_branch = branch->currentData().toString();
        const QString selected_model = QString::fromStdString(multiple.id);
        target->click();
        const int other_index = 1 - branch->currentIndex();
        branch->setCurrentIndex(other_index);
        QMetaObject::invokeMethod(branch, "activated", Qt::DirectConnection, Q_ARG(int, other_index));
        remove->trigger();
        require(!target->isChecked() && removed_branches == studio::ModelWeightSelection{{selected_model, selected_branch}},
                "Deletion used the displayed branch instead of the checked branch");
        model_row->setCheckState(0, Qt::Checked);
        remove->trigger();
        require(removed_branches.size() == 2 && model_clears == 2,
                "Checking an Inference row did not target only its branches");
        select_all->click();
        remove->trigger();
        require(model_clears == 3, "Inference Select all did not target the complete model list");
    }
    const auto export_directory = temporary.filePath("Export");
    require(QDir().mkpath(export_directory), "cannot create export destination");
    QTimer export_dialog;
    QObject::connect(&export_dialog, &QTimer::timeout, [&] {
        if (auto* dialog = qobject_cast<QFileDialog*>(QApplication::activeModalWidget())) {
            dialog->findChild<QLineEdit*>("fileNameEdit")->setText(export_directory);
            QMetaObject::invokeMethod(dialog, "accept", Qt::QueuedConnection);
        }
    });
    export_dialog.start(20);
    workspace.export_model_requested(node, QString::fromStdString(added.id));
    export_dialog.stop();
    const auto exports = QDir(export_directory).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    require(exports.size() == 1, "model export did not create a bundle");
    QDir bundle(QDir(export_directory).filePath(exports.front()));
    QFile manifest(bundle.filePath("model.json"));
    require(manifest.open(QIODevice::ReadOnly), "model export manifest is missing");
    const auto exported = QJsonDocument::fromJson(manifest.readAll()).object();
    require(exported.value("format") == "deep_learning_project_model" &&
            exported.value("name") == QString::fromStdString(added.name) && bundle.exists("weights.pt") &&
            changes == 0 && !project.is_dirty(), "model export changed data or lost bundle metadata");
    // The copy-only weight fixture must fail in the CPU worker, without running a real model.
    execution_failure_contract(project, workspace, node, added, host);
    // Exercise real CPU checkpoint completion through the Qt job boundary.
    at::set_num_threads(1);
    service.synchronize();
    service.set_segmentation_sample_empty("sample");
    service.set_sample_split("sample", "train");
    service.task().training.image_width = service.task().training.image_height = 64;
    service.task().training.batch_size = 1;
    service.task().training.workers = 0;
    studio::ExecutionModule execution(project, workspace, &host);
    execution.log = [](const QString&) {};
    execution.show_log = [] {};
    execution.editing_changed = [](bool) {};
    execution.runtime_status = [](const QString&, const char*) {};
    QTimer training_dialogs;
    QString training_error;
    QObject::connect(&training_dialogs, &QTimer::timeout, [&] {
        if (auto* dialog = qobject_cast<QInputDialog*>(QApplication::activeModalWidget())) {
            dialog->setTextValue("CPU");
            dialog->accept();
        } else if (auto* message = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
            if (message->windowTitle() != "Inference device fallback") {
                training_error = message->text();
            }
            message->accept();
        }
    });
    workspace.edit_node(&project.active_workflow().document.graph, node, {});
    training_dialogs.start(5);
    QString stopped_model;
    QString resumed_model;
    int paused_epoch = 0;
    for (int scenario = 0; scenario < 8; ++scenario) {
        service.task().training.epochs = scenario == 2 ? 3 : (scenario == 4 || scenario == 7 ? 1 : 100);
        service.task().training.save_interval = scenario == 2 ? 2 : (scenario == 4 || scenario == 6 || scenario == 7 ? 50 : 1);
        if (scenario == 3) {
            service.task().training.scheduler = "adaptive";
        }
        QString resume_progress;
        bool pause_verified = false;
        QStringList training_messages;
        execution.log = [&](const QString& text) { training_messages.push_back(text); };
        QEventLoop finished;
        execution.changed = [&] { finished.quit(); };
        execution.status = [&](const QString& text, int) {
            if ((scenario == 3 || scenario == 5 || scenario == 6) && text == "Training paused") {
                const auto* active = service.find_model(QString::fromStdString(service.task().runtime.training_model_id));
                QPushButton* resume = workspace.findChild<QPushButton*>("trainingResumeButton");
                QPushButton* stop = workspace.findChild<QPushButton*>("trainingStopButton");
                QSpinBox* epochs = workspace.findChild<QSpinBox*>("trainingEpochs");
                QSpinBox* interval = workspace.findChild<QSpinBox*>("trainingSaveInterval");
                QLabel* phase = workspace.findChild<QLabel*>("trainingRuntimeState");
                QProgressBar* progress = workspace.findChild<QProgressBar*>("trainingProgress");
                if (active) {
                    paused_epoch = active->completed_epochs;
                    resumed_model = QString::fromStdString(active->id);
                    const QDir assets(QString::fromStdString(active->asset_directory));
                    const size_t rows = service.models().size();
                    execution.start_training(node);
                    QTableWidget* queue = workspace.findChild<QTableWidget*>("jobTable");
                    const bool queued = queue && queue->rowCount() == 2;
                    if (queued) {
                        workspace.queue_action(queue->item(1, 0)->data(Qt::UserRole).toULongLong(),
                                               studio::QueueAction::Cancel);
                    }
                    pause_verified = queued && queue->rowCount() == 1 && execution.is_running() && service.models().size() == rows &&
                        paused_epoch > 0 && paused_epoch < 50 &&
                        resume && resume->isEnabled() && stop && stop->isEnabled() &&
                        epochs && epochs->isEnabled() && interval && interval->isEnabled() &&
                        phase && phase->property("runtimeState").toString() == "paused" &&
                        progress && progress->value() == paused_epoch &&
                        assets.exists("best.pt") == (scenario != 6) &&
                        assets.exists("last.pt") == (scenario != 6);
                }
                if (pause_verified && scenario == 3) {
                    resume->click();
                } else if (stop && stop->isEnabled()) {
                    stop->click();
                } else {
                    execution.stop();
                }
            }
            if ((scenario == 1 || scenario == 4 || (scenario == 3 && pause_verified)) &&
                text.startsWith("Training epoch ")) {
                resume_progress = text;
                execution.stop();
            }
        };
        studio::TrainingLaunchRequest request;
        if (scenario == 4) {
            request.mode = "resume";
            request.model_id = resumed_model;
        }
        execution.start_training(node, request);
        require(training_error.isEmpty() && execution.is_running(), "CPU training did not start");
        const QString started_id = QString::fromStdString(service.task().runtime.training_model_id);
        const QDir started_assets(QString::fromStdString(service.find_model(started_id)->asset_directory));
        if (scenario == 0) {
            execution.stop();
        } else if (scenario == 3 || scenario == 5 || scenario == 6) {
            execution.pause();
        }
        // The start notification may be synchronous, before this event loop runs.
        finished.exec();
        const auto* row = service.find_model(QString::fromStdString(service.task().runtime.training_model_id));
        if (scenario == 0 || scenario == 6) {
            studio::ProjectManager reopened;
            reopened.open_project(project.project_file());
            studio::TaskWorkspaceService saved(reopened.active_workflow().document.graph, node);
            require(!service.find_model(started_id) && !saved.find_model(started_id) && !started_assets.exists() &&
                        saved.task().runtime.training_model_id.empty() && (scenario == 0 || pause_verified),
                    "Stop before the first interval retained a model or run directory");
            continue;
        }
        require(row, "training completion lost its ModelEntry");
        if (scenario == 7) {
            require(row->training_status == jocelin::model::ModelTrainingStatus::Failed &&
                        row->weights.empty() && !started_assets.exists("last.pt") && !started_assets.exists("best.pt"),
                    "natural completion without a checkpoint must fail");
            continue;
        }
        const auto* checkpoint = jocelin::model::find_training_weight(*row);
        const auto expected = scenario == 2 ? jocelin::model::ModelTrainingStatus::Completed
                                           : jocelin::model::ModelTrainingStatus::Stopped;
        require(row->training_status == expected, "Qt stored the wrong training lifecycle state");
        require(row->completed_epochs >= 1 && checkpoint &&
                    QFileInfo(QString::fromStdString(checkpoint->path)).fileName() == "best.pt",
                "Qt did not register Best from a successful save");
        const QDir assets(QString::fromStdString(row->asset_directory));
        const auto last = jocelin::checkpoint::inspect_checkpoint(assets.filePath("last.pt").toStdString());
        const int saved_epoch = scenario == 2 ? 2 : row->completed_epochs;
        require(last.completed_epochs == saved_epoch && last.resumable(),
                "Last does not contain the last saved full epoch");
        if (scenario == 2) {
            require(row->completed_epochs == 3, "a final epoch outside the save interval did not complete");
        }
        if (scenario == 1) {
            stopped_model = QString::fromStdString(row->id);
        } else if (scenario == 3) {
            require(pause_verified && row->completed_epochs > paused_epoch &&
                        QString::fromStdString(row->id) == resumed_model &&
                        last.num_epochs == 100 && last.scheduler_type == "cosine",
                    "in-memory Resume did not continue the paused runtime");
        } else if (scenario == 4) {
            require(QString::fromStdString(row->id) == resumed_model &&
                        resume_progress.endsWith(" / 100") && service.task().training.epochs == 1,
                    "disk Resume did not use the saved model and total epoch count");
        } else if (scenario == 5) {
            require(pause_verified && row->completed_epochs == paused_epoch &&
                        training_messages.filter("Saved last.pt at epoch").size() == 1 &&
                        training_messages.filter("Saved best.pt at epoch").size() == 1,
                    "Stop while paused did not save the current epoch exactly once per artifact");
        }
        studio::ProjectManager verified;
        verified.open_project(project.project_file());
        const studio::TaskWorkspaceService loaded(verified.active_workflow().document.graph, node);
        require(loaded.task().training.save_interval == service.task().training.save_interval,
                "the training save interval did not survive reopening");
    }
    // An SG patch run records the network execution size on its model row, and
    // the checkpoint backfill restores that size when the run ends.
    execution.status = [](const QString&, int) {};
    execution.log = [](const QString&) {};
    service.task().training.by_patch = true;
    service.task().training.image_width = service.task().training.image_height = 512;
    service.task().training.patch_size = {128, 256};
    service.task().training.step_size = {64, 128};
    service.task().training.epochs = 1;
    service.task().training.save_interval = 1;
    QEventLoop patch_finished;
    execution.changed = [&] { patch_finished.quit(); };
    studio::TrainingLaunchRequest patch_request;
    execution.start_training(node, patch_request);
    require(execution.is_running() && training_error.isEmpty(), "SG patch training did not start");
    const QString patch_model_id = QString::fromStdString(service.task().runtime.training_model_id);
    auto* patch_row = service.find_model(patch_model_id);
    require(patch_row && patch_row->image_height == 128 && patch_row->image_width == 256,
            "new SG patch model row did not record the patch execution size");
    // Break the recorded size so only the checkpoint backfill can restore it.
    patch_row->image_height = 1;
    patch_row->image_width = 1;
    patch_finished.exec();
    patch_row = service.find_model(patch_model_id);
    require(patch_row && patch_row->training_status == jocelin::model::ModelTrainingStatus::Completed &&
                patch_row->image_height == 128 && patch_row->image_width == 256,
            "SG patch checkpoint backfill did not restore the patch execution size");
    service.task().training.by_patch = false;
    service.task().training.image_width = service.task().training.image_height = 64;
    service.task().training.epochs = 100;
    service.task().training.save_interval = 1;
    execution.status = [](const QString&, int) {};
    QStringList inference_messages;
    execution.log = [&](const QString& text) { inference_messages.push_back(text); };
    QEventLoop inferred;
    execution.changed = [&] { inferred.quit(); };
    execution.start_inference(node, {stopped_model, "libtorch_fp32",
        {jocelin::config::DeviceType::Gpu, 999, "cuda:999"}});
    require(execution.is_running() && training_error.isEmpty(), "Stopped checkpoint could not start inference");
    inferred.exec();
    require(inference_messages.filter("Inference device fallback: cuda:999 -> cpu").size() == 1,
            "Qt must report the actual inference device once");
    require(service.inference_result(stopped_model, "libtorch_fp32"), "Stopped model did not produce inference results");
    for (const QString& mode : QStringList{"inherit", "transfer"}) {
        QEventLoop finished;
        execution.changed = [&] { finished.quit(); };
        studio::TrainingLaunchRequest request;
        request.mode = mode;
        request.model_id = stopped_model;
        execution.start_training(node, request);
        require(execution.is_running() && training_error.isEmpty(),
                "Stopped checkpoint could not start inheritance or transfer");
        const studio::ProjectModel* created = service.find_model(
            QString::fromStdString(service.task().runtime.training_model_id));
        require(created && created->parent_model_id == stopped_model.toStdString() &&
                    created->creation_mode == (mode == "inherit"
                        ? jocelin::model::ModelCreationMode::InheritTraining
                        : jocelin::model::ModelCreationMode::TransferTraining) && training_error.isEmpty(),
                "Stopped checkpoint lost its inheritance or transfer lineage");
        execution.stop();
        finished.exec();
    }
    training_dialogs.stop();
    training_device_fallback_contract(service, QDir(temporary.path()).filePath("device-fallback"));
    // Delete through the real browser -> ModelActions -> ProjectManager path.
    // Include an empty model and verify every workspace and persisted owner.
    studio::ProjectModel empty = added;
    empty.id.clear();
    empty.weights.clear();
    empty.asset_directory = QDir(project.node_models_directory(node)).filePath("empty").toStdString();
    require(QDir().mkpath(QString::fromStdString(empty.asset_directory)), "cannot create empty model fixture");
    service.add_model(empty);
    const int peer = project.active_workflow().document.graph.add_task_node({"sg"});
    project.active_workflow().document.positions[peer] = {200, 0};
    studio::ProjectModel peer_model = empty;
    peer_model.asset_directory = QDir(project.node_models_directory(peer)).filePath("peer").toStdString();
    require(QDir().mkpath(QString::fromStdString(peer_model.asset_directory)), "cannot create peer model fixture");
    studio::TaskWorkspaceService peer_service(project.active_workflow().document.graph, peer);
    peer_service.add_model(peer_model);
    project.mark_active_dirty();
    project.save_project();
    QStringList removed_directories;
    for (const studio::ProjectModel& value : service.models()) {
        removed_directories.push_back(QString::fromStdString(value.asset_directory));
    }
    models.models_changed = [&] { ++changes; workspace.refresh_models(); };
    workspace.edit_node(&project.active_workflow().document.graph, node, {});
    QWidget* browser = workspace.findChild<QWidget*>("inferenceProjectModelBrowser");
    QCheckBox* select_all = browser ? browser->findChild<QCheckBox*>("projectModelSelectAllCheckBox") : nullptr;
    QAction* remove = browser ? browser->findChild<QAction*>("projectModelDeleteAction") : nullptr;
    require(select_all && remove && select_all->isEnabled(), "Select all is unavailable in the Task workspace");
    QTimer deletion_dialogs;
    QObject::connect(&deletion_dialogs, &QTimer::timeout, [&] {
        QMessageBox* message = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
        if (message && message->button(QMessageBox::Yes)) {
            message->button(QMessageBox::Yes)->click();
        }
    });
    select_all->click();
    deletion_dialogs.start(5);
    remove->trigger();
    deletion_dialogs.stop();
    require(service.models().empty() && service.task().runtime.results.empty() &&
            service.task().runtime.training_model_id.empty(), "Select all deletion retained model state");
    for (QTreeWidget* list : workspace.findChildren<QTreeWidget*>("projectModelBrowserList")) {
        require(list->topLevelItemCount() == 0, "a workspace retained deleted model rows");
    }
    QWidget* detail = browser->findChild<QWidget*>("projectModelDetailCard");
    for (QLabel* label : detail->findChildren<QLabel*>()) {
        require(label->toolTip().isEmpty(), "deleted model asset path remained in details");
    }
    for (const QString& directory : removed_directories) {
        require(!QDir(directory).exists(), "deleted model assets remain");
    }
    require(!QDir(QFileInfo(project.node_models_directory(node)).absolutePath() + "/inference").exists(),
            "deleted model inference assets remain");
    studio::ProjectManager reopened;
    reopened.open_project(project.project_file());
    require(studio::TaskWorkspaceService(reopened.active_workflow().document.graph, node).models().empty() &&
            studio::TaskWorkspaceService(reopened.active_workflow().document.graph, peer).models().size() == 1 &&
            QDir(QString::fromStdString(peer_model.asset_directory)).exists(),
            "Select all deletion failed persistence or affected another Node");
    std::cout << "Standalone feature modules passed\n";
    return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n'; return 1;
}
