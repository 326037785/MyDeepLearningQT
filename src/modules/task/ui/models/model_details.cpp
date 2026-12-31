#include "modules/task/ui/models/project_model_browser.h"

#include "common/ui/icon_provider.h"
#include "common/ui/ui_metrics.h"
#include "modules/task/application/catalog/task_module_catalog.h"
#include "modules/task/application/task_workspace_service.h"
#include "modules/task/integration/storage/model_weight_assets.h"
#include "modules/task/ui/models/model_presentation.h"
#include "modules/task/ui/pages/task_page_ui.h"
#include "modules/task/ui/results/result_metrics_view.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDialog>
#include <QGridLayout>
#include <QGuiApplication>
#include <QHeaderView>
#include <QLabel>
#include <QMap>
#include <QMouseEvent>
#include <QWindow>
#include <QScrollBar>
#include <algorithm>
#include <QPainter>
#include <QStyledItemDelegate>
#include <QProgressBar>
#include <QScreen>
#include <QScrollArea>
#include <QStackedWidget>
#include <QTabBar>
#include <QTableWidget>
#include <QToolButton>
#include <QVBoxLayout>

#include <numeric>

namespace studio {
namespace {
using jocelin::config::WeightType;
using jocelin::model::ModelEntry;

QString text(const char* source) {
    return QCoreApplication::translate("studio::ModelDetails", source);
}

QString percent(std::optional<double> value) {
    return value ? QString::number(*value * 100, 'f', 2) + "%" : QStringLiteral("—");
}

QString network_name(const QString& spec) {
    static const QMap<QString, QString> names{
        {"sg-n-0", "PP-LiteSeg"}, {"sg-s-0", "EfficientViT"}, {"sg-m-0", "SegNeXt"},
        {"sg-m-1", "SegNeXt + Offset Learning"}, {"sg-m-2", "SegFormer"}, {"sg-l-0", "MetaSeg"},
        {"cls-n-0", "MobileNetV1"}, {"cls-s-0", "ResNet18"}, {"od-n-0", "YOLOv8n"},
        {"od-n-1", "YOLO26n"}, {"ad-n-0", "EfficientAD"}, {"ad-s-0", "PatchCore"}, {"ad-s-1", "PatchCore"}
    };
    return names.value(spec, spec);
}

QLabel* label(const QString& value, const char* role = "body") {
    auto* item = new QLabel;
    item->setTextFormat(Qt::PlainText);
    item->setProperty("detailRole", role);
    item->setWordWrap(true);
    item->setText(value);
    item->setMinimumWidth(0);
    return item;
}

QGridLayout* card(QVBoxLayout* page) {
    auto* frame = new QFrame;
    frame->setProperty("detailBox", true);
    page->addWidget(frame);
    auto* layout = new QGridLayout(frame);
    const int inset = ThemeTokens::Space3;
    layout->setContentsMargins(inset, inset, inset, inset);
    layout->setHorizontalSpacing(inset);
    layout->setVerticalSpacing(ThemeTokens::Space1);
    return layout;
}

QVBoxLayout* page_layout(QStackedWidget* stack) {
    auto* scroll = new QScrollArea;
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setWidgetResizable(true);
    auto* page = new QWidget;
    auto* layout = new QVBoxLayout(page);
    layout->setContentsMargins(ThemeTokens::Space4, ThemeTokens::Space4, ThemeTokens::Space4, ThemeTokens::Space4);
    layout->setSpacing(ThemeTokens::Space3);
    layout->setAlignment(Qt::AlignTop);
    scroll->setWidget(page);
    stack->addWidget(scroll);
    return layout;
}

void add_scores(QVBoxLayout* page, const QList<QPair<QString, std::optional<double>>>& values) {
    QGridLayout* scores = card(page);
    int col = 0;
    for (const auto& value : values) {
        scores->addWidget(label(value.first, "caption"), 0, col);
        scores->addWidget(label(percent(value.second), "score"), 1, col);
        scores->setColumnStretch(col++, 1);
    }
}

void add_bars(QVBoxLayout* page, const ModelEntry& model, const QString& title,
              const std::vector<std::optional<double>>& values) {
    if (values.empty()) {
        return;
    }
    page->addWidget(label(title, "heading"));
    auto* rows = new QGridLayout;
    rows->setColumnStretch(1, 1);
    rows->setVerticalSpacing(ThemeTokens::Space2);
    page->addLayout(rows);
    for (int i = 0; i < static_cast<int>(values.size()); ++i) {
        const QString name = i < static_cast<int>(model.classes.size()) ?
            QString::fromStdString(model.classes[i].name) : QString::number(i);
        QLabel* caption = label(name);
        caption->setMaximumWidth(ThemeTokens::Space5 * 5);
        caption->setToolTip(name);
        auto* bar = new QProgressBar;
        bar->setRange(0, 10000);
        bar->setValue(qRound(values[i].value_or(0) * 10000));
        bar->setTextVisible(false);
        bar->setFixedHeight(ThemeTokens::Space2);
        bar->setProperty("classColor", i % 3);
        rows->addWidget(caption, i, 0);
        rows->addWidget(bar, i, 1);
        rows->addWidget(label(percent(values[i])), i, 2, Qt::AlignRight);
    }
}

class MatrixDelegate final : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override {
        const double ratio = index.data(Qt::UserRole).toDouble();
        QColor tint("#087A5C");
        tint.setAlphaF(0.06 + 0.88 * ratio);
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        painter->setPen(Qt::NoPen);
        painter->setBrush(tint);
        painter->drawRoundedRect(option.rect.adjusted(2, 2, -2, -2), ThemeTokens::Space1, ThemeTokens::Space1);
        painter->setPen(ratio > 0.65 ? QColor(Qt::white) : option.palette.text().color());
        painter->drawText(option.rect, Qt::AlignCenter, index.data().toString());
        painter->restore();
    }
};

void add_matrix(QVBoxLayout* page, const ModelEntry& model,
                const std::vector<std::vector<std::uint64_t>>& matrix) {
    if (matrix.empty()) {
        return;
    }
    page->addWidget(label(text("Confusion matrix · % by actual class"), "heading"));
    auto* table = new QTableWidget;
    QStringList ids;
    for (int row = 0; row < static_cast<int>(matrix.size()); ++row) {
        ids << QString::number(row);
    }
    populate_confusion_matrix_table(table, matrix, ids, ids);
    table->setItemDelegate(new MatrixDelegate(table));
    table->setShowGrid(false);
    table->setFrameShape(QFrame::NoFrame);
    table->setFocusPolicy(Qt::NoFocus);
    table->horizontalHeader()->setMinimumSectionSize(ThemeTokens::Space5 * 2);
    table->horizontalHeader()->setSectionResizeMode(ids.size() > 6 ? QHeaderView::Fixed : QHeaderView::Stretch);
    table->horizontalHeader()->setDefaultSectionSize(ThemeTokens::Space5 * 3);
    table->verticalHeader()->setSectionResizeMode(QHeaderView::Fixed);
    const int height = UiMetrics::for_widget(table).control_height + ThemeTokens::Space2;
    table->verticalHeader()->setDefaultSectionSize(height);
    table->setFixedHeight(height * (qMin(ids.size(), 6) + 2));
    const auto name = [&](int i) {
        return i < static_cast<int>(model.classes.size()) ? QString::fromStdString(model.classes[i].name) : ids[i];
    };
    for (int row = 0; row < ids.size(); ++row) {
        table->verticalHeaderItem(row)->setToolTip(name(row));
        table->horizontalHeaderItem(row)->setToolTip(name(row));
        const auto total = std::accumulate(matrix[row].begin(), matrix[row].end(), std::uint64_t{0});
        for (int col = 0; col < ids.size(); ++col) {
            QTableWidgetItem* cell = table->item(row, col);
            const double ratio = total ? static_cast<double>(matrix[row][col]) / total : 0;
            cell->setToolTip(text("Actual %1 · Predicted %2 · %3").arg(name(row), name(col), cell->text()));
            cell->setText(total ? QString::number(100 * ratio, 'f', 1) : QStringLiteral("—"));
            cell->setData(Qt::UserRole, ratio);
        }
    }
    page->addWidget(table);
}

void evaluation(QVBoxLayout* page, const ModelEntry& model, const TaskWorkspaceService* service,
                const jocelin::model::ModelWeight* weight) {
    const auto* results = service && weight ?
        service->inference_result(QString::fromStdString(model.id), QString::fromStdString(weight->id)) : nullptr;
    if (weight) {
        page->addWidget(label(task_page::weight_type_label(weight->format) + "  ·  " +
                              QString::fromStdString(weight->id), "caption"));
    }
    if (results && !results->samples.empty()) {
        const auto& metrics = service->full_metrics(*results);
        if (const auto* sg = std::get_if<jocelin::metric::sg::SgMetrics>(&metrics); sg && sg->available) {
            add_scores(page, {{text("Mean IoU"), sg->mean_iou}, {text("Pixel accuracy"), sg->pixel_accuracy},
                              {text("F1 score"), sg->f1}});
            add_bars(page, model, text("IoU by class"), sg->per_class_iou);
            add_matrix(page, model, sg->confusion_matrix);
            return;
        }
        if (const auto* cls = std::get_if<jocelin::metric::cls::ClsScopeMetrics>(&metrics); cls && cls->available) {
            add_scores(page, {{text("Accuracy"), cls->accuracy}, {text("Recall"), cls->recall}, {text("F1 score"), cls->f1}});
            add_bars(page, model, text("F1 by class"), {cls->per_class_f1.begin(), cls->per_class_f1.end()});
            add_matrix(page, model, cls->confusion_matrix);
            return;
        }
        if (const auto* od = std::get_if<jocelin::metric::od::OdScopeMetrics>(&metrics); od && od->available()) {
            const auto counts = od->overall();
            add_scores(page, {{text("Precision"), counts.precision()}, {text("Recall"), counts.recall()},
                              {text("F1 score"), counts.f1()}});
            std::vector<std::optional<double>> values;
            for (const auto& item : od->per_class) {
                values.push_back(item.f1());
            }
            add_bars(page, model, text("F1 by class"), values);
            return;
        }
        if (const auto* ad = std::get_if<jocelin::result::ad::AdMetrics>(&metrics); ad && ad->image_auroc) {
            add_scores(page, {{"Image AUROC", ad->image_auroc}});
            return;
        }
    }
    page->addWidget(label(text("No evaluation results for this weight."), "caption"));
}
} // namespace

class ModelDetailWindow final : public QDialog {
public:
    explicit ModelDetailWindow(QWidget* parent)
        : QDialog(parent, Qt::Tool | Qt::FramelessWindowHint) {
        setObjectName("projectModelDetailCard");
        setWindowTitle(text("Model details"));
        setAttribute(Qt::WA_DeleteOnClose);
        setAttribute(Qt::WA_TranslucentBackground);
        setSizeGripEnabled(true);
        setMinimumSize(14 * ThemeTokens::Space5, 13 * ThemeTokens::Space5);
        auto* outer = new QVBoxLayout(this);
        outer->setContentsMargins(ThemeTokens::Space1, ThemeTokens::Space1, ThemeTokens::Space1, ThemeTokens::Space1);
        setMouseTracking(true);
    }

    QString model_id;
    QString weight_id;
    QTabBar* tabs = nullptr;
    QStackedWidget* stack = nullptr;
    QLabel* metric_name = nullptr;
    QLabel* metric_value = nullptr;

    void set_metric(const ModelEntry& model) {
        metric_name->setText(QString::fromStdString(model.metric_name));
        metric_value->setText(percent(model.metric));
        metric_name->parentWidget()->setVisible(!model.metric_name.empty());
    }

protected:
    Qt::Edges resize_edges(const QPoint& point) const {
        Qt::Edges edges;
        if (point.x() < ThemeTokens::Space1) { edges |= Qt::LeftEdge; }
        if (point.y() < ThemeTokens::Space1) { edges |= Qt::TopEdge; }
        if (point.x() >= width() - ThemeTokens::Space1) { edges |= Qt::RightEdge; }
        if (point.y() >= height() - ThemeTokens::Space1) { edges |= Qt::BottomEdge; }
        return edges;
    }

    void mouseMoveEvent(QMouseEvent* event) override {
        const Qt::Edges edges = resize_edges(event->pos());
        if (edges == (Qt::LeftEdge | Qt::TopEdge) || edges == (Qt::RightEdge | Qt::BottomEdge)) {
            setCursor(Qt::SizeFDiagCursor);
        } else if (edges == (Qt::RightEdge | Qt::TopEdge) || edges == (Qt::LeftEdge | Qt::BottomEdge)) {
            setCursor(Qt::SizeBDiagCursor);
        } else if (edges & (Qt::LeftEdge | Qt::RightEdge)) {
            setCursor(Qt::SizeHorCursor);
        } else if (edges) {
            setCursor(Qt::SizeVerCursor);
        } else {
            unsetCursor();
        }
    }

    void mousePressEvent(QMouseEvent* event) override {
        const Qt::Edges edges = resize_edges(event->pos());
        if (edges && event->button() == Qt::LeftButton && windowHandle() && windowHandle()->startSystemResize(edges)) {
            return;
        }
        QDialog::mousePressEvent(event);
    }

    bool eventFilter(QObject* watched, QEvent* event) override {
        if (event->type() == QEvent::MouseButtonPress && windowHandle()) {
            auto* mouse = static_cast<QMouseEvent*>(event);
            if (mouse->button() == Qt::LeftButton && windowHandle()->startSystemMove()) {
                return true;
            }
        }
        return QDialog::eventFilter(watched, event);
    }
};

void ProjectModelBrowser::set_detail_service(const TaskWorkspaceService* service) {
    if (detail_service_ != service) {
        const auto windows = detail_windows_;
        for (auto* window : windows) {
            window->close();
        }
    }
    detail_service_ = service;
}

void ProjectModelBrowser::open_details() {
    const auto* model = current_model();
    if (!model) {
        return;
    }
    const auto selected = selected_weights();
    const QString id = current_model_id();
    const QString weight_id = selected.empty() ? QString{} : selected.front().second;
    for (auto* window : detail_windows_) {
        if (window->model_id == id && window->weight_id == weight_id) {
            window->raise();
            window->activateWindow();
            return;
        }
    }
    auto* popup = new ModelDetailWindow(this);
    popup->model_id = id;
    popup->weight_id = weight_id;
    detail_windows_.append(popup);
    connect(popup, &QDialog::finished, this, [this, popup] {
        detail_windows_.removeOne(popup);
        popup->setObjectName({});
    });
    populate_details(popup, model);
    const QPoint anchor = details_->mapToGlobal(details_->rect().bottomRight());
    const auto* screen = QGuiApplication::screenAt(anchor);
    const QRect bounds = (screen ? screen : QGuiApplication::primaryScreen())->availableGeometry();
    const int width = qMin(bounds.width(), 18 * ThemeTokens::Space5);
    const int height = qMin(bounds.height() - ThemeTokens::Space5 * 2, 27 * ThemeTokens::Space5);
    popup->resize(width, height);
    popup->move(qBound(bounds.left(), anchor.x() - width, bounds.right() - width + 1),
                qBound(bounds.top(), anchor.y(), bounds.bottom() - height + 1));
    popup->show();
}

void ProjectModelBrowser::refresh_training_metric() {
    if (!detail_service_) {
        return;
    }
    for (auto* window : detail_windows_) {
        if (const auto* model = detail_service_->find_model(window->model_id)) {
            window->set_metric(*model);
        }
    }
}

void ProjectModelBrowser::refresh_details() {
    const auto windows = detail_windows_;
    for (auto* popup : windows) {
        const auto found = std::find_if(models_.begin(), models_.end(), [popup](const ModelEntry& entry) {
            return QString::fromStdString(entry.id) == popup->model_id;
        });
        if (found == models_.end() || (!popup->weight_id.isEmpty() &&
            !jocelin::model::find_weight(*found, popup->weight_id.toStdString()))) {
            popup->close();
        } else {
            populate_details(popup, &*found);
        }
    }
}

void ProjectModelBrowser::populate_details(ModelDetailWindow* popup, const ModelEntry* model) {
    const auto* weight = jocelin::model::find_weight(*model, popup->weight_id.toStdString());
    const int tab = popup->tabs ? popup->tabs->currentIndex() : 0;
    const int scroll = popup->stack ?
        static_cast<QScrollArea*>(popup->stack->currentWidget())->verticalScrollBar()->value() : 0;
    const std::string task = jocelin::config::to_string(model->task);
    const auto* module = find_task_module(task);
    const QString title = module ? text(module->display_name) : QString::fromStdString(task);
    const QString capacity = model_scale_name(QString::fromStdString(jocelin::config::to_string(model->model_scale)));
    const QString spec = QString::fromStdString(jocelin::config::format_model_spec(model->task, model->model_scale, model->model_index));
    const QString network = network_name(spec);
    const QString size = QStringLiteral("%1 × %2").arg(model->image_width).arg(model->image_height);
    QLayout* outer = popup->layout();
    if (outer->count()) {
        delete outer->itemAt(0)->widget();
    }
    auto* surface = new QFrame(popup);
    surface->setObjectName("modelDetailSurface");
    surface->setCursor(Qt::ArrowCursor);
    outer->addWidget(surface);
    auto* root = new QVBoxLayout(surface);
    root->setContentsMargins(1, 1, 1, 1);
    root->setSpacing(0);
    auto* drag_area = new QWidget;
    drag_area->setAttribute(Qt::WA_StyledBackground, false);
    drag_area->installEventFilter(popup);
    auto* header = new QGridLayout(drag_area);
    const int padding = ThemeTokens::Space4;
    header->setContentsMargins(padding, padding, padding, ThemeTokens::Space2);
    header->setHorizontalSpacing(ThemeTokens::Space3);
    header->setVerticalSpacing(ThemeTokens::Space1);
    auto* icon = label({}, "icon");
    icon->setPixmap(IconProvider::icon("task-" + QString::fromStdString(task)).pixmap(ThemeTokens::Space5));
    icon->setAlignment(Qt::AlignCenter);
    header->addWidget(icon, 0, 0, 2, 1);
    const QString name = QString::fromStdString(model->name);
    auto* heading = label(name, "title");
    heading->setToolTip(name);
    heading->setWordWrap(false);
    heading->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    header->addWidget(heading, 0, 1);
    header->addWidget(label(title, "caption"), 1, 1);
    header->setColumnStretch(1, 1);
    auto* controls = new QHBoxLayout;
    controls->setSpacing(ThemeTokens::Space1);
    auto* pin = new QToolButton;
    pin->setObjectName("modelDetailPin");
    pin->setCheckable(true);
    pin->setChecked(popup->windowFlags().testFlag(Qt::WindowStaysOnTopHint));
    const auto update_pin = [pin] {
        IconProvider::configure(pin, "pin", pin->isChecked() ? text("Stop keeping on top") : text("Keep on top"), 16);
    };
    update_pin();
    connect(pin, &QToolButton::toggled, popup, [popup, update_pin](bool checked) {
        const QRect geometry = popup->geometry();
        popup->setWindowFlag(Qt::WindowStaysOnTopHint, checked);
        popup->setGeometry(geometry);
        popup->show();
        update_pin();
    });
    auto* close = new QToolButton;
    close->setObjectName("modelDetailClose");
    IconProvider::configure(close, "close", text("Close"), 16);
    connect(close, &QToolButton::clicked, popup, &QDialog::close);
    controls->addWidget(pin);
    controls->addWidget(close);
    header->addLayout(controls, 0, 2, Qt::AlignRight);
    header->addWidget(label(capacity, "badge"), 1, 2, Qt::AlignRight);
    header->setRowMinimumHeight(2, ThemeTokens::Space1);
    header->addWidget(label(QStringLiteral("%1    ·    %2    ·    %3").arg(spec, size,
        text("%1 classes").arg(model->classes.size())), "meta"), 3, 0, 1, 3);
    for (QLabel* part : drag_area->findChildren<QLabel*>()) {
        part->setAttribute(Qt::WA_TransparentForMouseEvents);
    }
    root->addWidget(drag_area);

    auto* tabs = new QTabBar;
    popup->tabs = tabs;
    tabs->setObjectName("modelDetailTabs");
    tabs->setExpanding(true);
    tabs->setDrawBase(false);
    tabs->addTab(text("Overview"));
    tabs->addTab(text("Evaluation"));
    tabs->addTab(text("Weights"));
    root->addWidget(tabs);
    auto* stack = new QStackedWidget;
    popup->stack = stack;
    root->addWidget(stack, 1);
    connect(tabs, &QTabBar::currentChanged, stack, &QStackedWidget::setCurrentIndex);

    auto* overview = page_layout(stack);
    auto* metric = card(overview);
    popup->metric_name = label({}, "caption");
    popup->metric_value = label({}, "primary");
    metric->addWidget(popup->metric_name, 0, 0);
    metric->addWidget(popup->metric_value, 1, 0);
    metric->addWidget(label(text("Validation"), "caption"), 0, 1, 2, 1, Qt::AlignRight);
    popup->set_metric(*model);
    if (detail_service_) {
        if (const auto* live = detail_service_->find_model(popup->model_id)) {
            popup->set_metric(*live);
        }
    }
    auto* config = card(overview);
    config->addWidget(label(text("Model configuration"), "heading"), 0, 0, 1, 2);
    config->setColumnStretch(0, 1);
    config->setColumnStretch(1, 1);
    const auto field = [config](int row, int col, const QString& caption, const QString& value) {
        config->setRowMinimumHeight(row * 3 + 1, ThemeTokens::Space2);
        config->addWidget(label(caption, "caption"), row * 3 + 2, col);
        config->addWidget(label(value), row * 3 + 3, col);
    };
    field(0, 0, text("Task"), title);
    field(0, 1, text("Network"), network);
    field(1, 0, text("Capacity"), capacity);
    field(1, 1, text("Input size"), size);
    field(2, 0, text("Classes"), QString::number(model->classes.size()));
    field(2, 1, text("Weight precision"), weight ? precision_label(weight->precision) : QStringLiteral("—"));

    evaluation(page_layout(stack), *model, detail_service_, weight);
    auto* weights = page_layout(stack);
    auto* summary = new QHBoxLayout;
    summary->addWidget(label(text("Runtime artifacts"), "heading"));
    summary->addStretch();
    weights->addLayout(summary);
    auto* formats = card(weights);
    int available = 0;
    int row = 0;
    for (WeightType type : {WeightType::LibTorch, WeightType::Onnx, WeightType::OpenVino, WeightType::TensorRt}) {
        QStringList precisions;
        const auto branches = jocelin::model::find_weights(*model, type);
        for (const auto* branch : branches) {
            if (ModelWeightAssets::missing(*branch).isEmpty()) {
                precisions << precision_label(branch->precision);
            }
        }
        precisions.removeDuplicates();
        const bool present = !precisions.empty();
        available += present;
        formats->setRowMinimumHeight(row, UiMetrics::for_widget(this).control_height + ThemeTokens::Space2);
        formats->addWidget(label(task_page::weight_type_label(type)), row, 0);
        const QString status = present ? precisions.join(" / ") + "   ✓" :
            branches.empty() ? QStringLiteral("—") : text("Missing file");
        formats->addWidget(label(status, present ? "available" : "caption"), row++, 1, Qt::AlignRight);
    }
    summary->addWidget(label(text("%1 / 4 available").arg(available), "caption"));
    if (!model->weights.empty()) {
        weights->addWidget(label(text("Weight variants"), "caption"));
        auto* variants = card(weights);
        int index = 0;
        for (const auto& branch : model->weights) {
            auto* id = label(QString::fromStdString(branch.id), &branch == weight ? "available" : "body");
            id->setToolTip(QString::fromStdString(branch.path));
            variants->addWidget(id, index, 0);
            variants->addWidget(label(ModelWeightAssets::missing(branch).empty() ?
                precision_label(branch.precision) : text("Missing file")), index++, 1, Qt::AlignRight);
        }
    }
    const QString created = QString::fromStdString(model->created_at);
    const QDateTime time = QDateTime::fromString(created, Qt::ISODate);
    if (!created.isEmpty()) {
        root->addWidget(label(text("Created %1").arg(time.isValid() ?
            time.toLocalTime().toString("yyyy-MM-dd  ·  HH:mm") : created), "footer"));
    }

    tabs->setCurrentIndex(tab);
    surface->show();
    outer->activate();
    static_cast<QScrollArea*>(stack->currentWidget())->verticalScrollBar()->setValue(scroll);
}

} // namespace studio
