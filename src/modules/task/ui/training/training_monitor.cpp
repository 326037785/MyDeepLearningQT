#include "modules/task/ui/training/training_monitor.h"
#include "modules/execution/integration/training_job.h"
#include "modules/task/ui/pages/task_page_ui.h"
#include <training/training_service.h>
#include <QDir>
#include <QFile>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QProgressBar>
#include <QPushButton>
#include <QToolTip>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>

namespace studio {

using task_page::set_runtime_state;

class LossChart final : public QWidget {
public:
    explicit LossChart(QWidget* parent = nullptr) : QWidget(parent) {
        setMouseTracking(true);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    }

    void reset(const jocelin::model::ModelEntry* model = nullptr,
               int through_epoch = std::numeric_limits<int>::max()) {
        points_.clear();
        cursor_ = 0;
        if (model && !model->asset_directory.empty()) {
            QFile file(QDir(QString::fromStdString(model->asset_directory)).filePath(
                QString::fromLatin1(jocelin::training::training_history_filename)));
            if (file.open(QIODevice::ReadOnly) && file.readLine().trimmed() == jocelin::training::training_history_header) {
                const auto read_optional = [](const QByteArray& field, std::optional<double>& value) {
                    if (field.isEmpty()) {
                        return true;
                    }
                    bool valid = false;
                    const double parsed = field.toDouble(&valid);
                    if (!valid || !std::isfinite(parsed)) {
                        return false;
                    }
                    value = parsed;
                    return true;
                };
                while (!file.atEnd()) {
                    const QByteArray line = file.readLine();
                    if (!line.endsWith('\n')) {
                        break;
                    }
                    const QList<QByteArray> fields = line.trimmed().split(',');
                    if (fields.size() != 5) {
                        continue;
                    }
                    bool valid_epoch = false;
                    bool valid_loss = false;
                    TrainingProgress point;
                    point.epoch = fields[0].toInt(&valid_epoch);
                    point.result.loss = fields[1].toDouble(&valid_loss);
                    point.result.validation_metric_name = fields[3].toStdString();
                    if (valid_epoch && point.epoch > through_epoch) {
                        break;
                    }
                    if (!valid_epoch || point.epoch < 1 ||
                        (!points_.empty() && point.epoch <= points_.back().epoch) ||
                        !valid_loss || !std::isfinite(point.result.loss) ||
                        !read_optional(fields[2], point.result.validation_loss) ||
                        !read_optional(fields[4], point.result.validation_metric)) {
                        continue;
                    }
                    points_.push_back(std::move(point));
                }
            }
        }
        update();
    }

    void add_point(const TrainingProgress& point) {
        if (points_.empty() || point.epoch > points_.back().epoch) {
            points_.push_back(point);
            update();
        }
    }

    const TrainingProgress* latest() const {
        return points_.empty() ? nullptr : &points_.back();
    }

protected:
    void mouseMoveEvent(QMouseEvent* event) override {
        if (points_.empty() || width() <= 88) { return; }
        const double epoch = 1 + (event->x() - 68.) / (width() - 88) * (points_.back().epoch - 1);
        auto it = std::lower_bound(points_.begin(), points_.end(), epoch,
            [](const TrainingProgress& p, double e) { return p.epoch < e; });
        if (it == points_.end() || (it != points_.begin() && epoch - (it - 1)->epoch < it->epoch - epoch)) {
            --it;
        }
        cursor_ = it->epoch;
        const auto& result = it->result;
        QString text = tr("Epoch %1\nTrain loss   %2").arg(cursor_).arg(result.loss, 0, 'g', 6);
        if (result.validation_loss) {
            text += tr("\nVal loss   %1").arg(*result.validation_loss, 0, 'g', 6);
        }
        if (result.validation_metric) {
            text += tr("\nVal %1   %2").arg(QString::fromStdString(result.validation_metric_name))
                .arg(*result.validation_metric, 0, 'g', 6);
        }
        QToolTip::showText(event->globalPos(), text, this);
        update();
    }

    void leaveEvent(QEvent*) override {
        cursor_ = 0;
        QToolTip::hideText();
        update();
    }

    void mousePressEvent(QMouseEvent* e) override {
        if (train_key_.contains(e->pos())) { train_visible_ = !train_visible_; }
        if (val_key_.contains(e->pos())) { val_visible_ = !val_visible_; }
        update();
    }

    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.fillRect(rect(), QColor("#F3F6F8"));
        if (width() <= 100) { return; }
        const QColor train("#3978C5"), val("#CE7724"), metric("#008F78"), ink("#253948");
        const int last = points_.empty() ? 1 : points_.back().epoch;
        const int span = qMax(1, last - 1);
        const auto x = [&](int epoch) { return 68. + (width() - 88.) * (epoch - 1) / span; };
        double low = std::numeric_limits<double>::max(), high = std::numeric_limits<double>::lowest();
        const auto include = [&](double value) {
            low = std::min(low, value);
            high = std::max(high, value);
        };
        QString name;
        bool has_metric = false;
        for (const auto& pt : points_) {
            if (train_visible_) { include(pt.result.loss); }
            if (val_visible_ && pt.result.validation_loss) { include(*pt.result.validation_loss); }
            if (pt.result.validation_metric) {
                has_metric = true;
                name = QString::fromStdString(pt.result.validation_metric_name);
            }
        }
        if (low > high) { low = 0; high = 1; }
        const double pad = qMax((high - low) * .06, qMax(1e-6, std::abs(high) * .01));
        low = low >= 0 ? qMax(0., low - pad) : low - pad;
        high += pad;
        const auto tick_step = [](double target) {
            const double unit = std::pow(10., std::floor(std::log10(target)));
            const double fraction = target / unit;
            return unit * (fraction <= 1 ? 1 : fraction <= 2 ? 2 : fraction <= 5 ? 5 : 10);
        };
        const int gap = height() >= 600 ? 18 : 12;
        const int first_height = has_metric ? qRound((height() - gap) * .53) : height();
        const QRectF first(0, 0, width(), first_height);
        const QRectF second(0, first_height + gap, width(), height() - first_height - gap);
        const int top = height() < 350 ? 36 : 48;
        const int foot = height() < 350 ? 25 : 32;
        const QRectF upper = first.adjusted(68, top, -20, -foot);
        const QRectF lower = second.adjusted(68, top, -20, -foot);
        const double step = tick_step((high - low) / qBound(2, int(upper.height() / 52), 7));
        low = std::floor(low / step) * step;
        high = std::ceil(high / step) * step;
        const int epoch_step = int(tick_step(qMax(1., double(span) / qBound(1, int(upper.width() / 76), 12))));
        const auto axes = [&](QRectF frame, QRectF plot, const QString& title, double min, double max, int ticks) {
            painter.setBrush(Qt::white);
            painter.setPen(QColor("#DCE4E9"));
            painter.drawRoundedRect(frame.adjusted(.5, .5, -.5, -.5), 6, 6);
            painter.setBrush(Qt::NoBrush);
            QFont heading = font();
            heading.setPixelSize(14);
            heading.setWeight(QFont::DemiBold);
            painter.setFont(heading);
            painter.setPen(ink);
            painter.drawText(QRectF(16, frame.top() + (top - 28) / 2, width() - 32, 24),
                             Qt::AlignVCenter | Qt::AlignLeft, title);
            painter.setFont(font());
            const auto draw_epoch = [&](int epoch) {
                painter.setPen(QColor("#607584"));
                const double center = qMin(x(epoch), width() - 27.);
                painter.drawText(QRectF(center - 27, plot.bottom() + 3, 54, 20),
                                 Qt::AlignCenter, QString::number(epoch));
            };
            painter.drawText(QRectF(4, plot.bottom() + 3, 46, 20), Qt::AlignCenter, tr("Epoch"));
            draw_epoch(1);
            for (int epoch = epoch_step; epoch < last; epoch += epoch_step) {
                if (x(epoch) - x(1) >= 50 && x(last) - x(epoch) >= 56) { draw_epoch(epoch); }
            }
            if (last > 1) { draw_epoch(last); }
            for (int i = 0; i <= ticks; ++i) {
                const double t = double(i) / ticks;
                const double y = plot.bottom() - plot.height() * t;
                painter.setPen(QColor("#E6EBEF"));
                painter.drawLine(QPointF(plot.left(), y), QPointF(plot.right(), y));
                painter.setPen(QColor("#5C7180"));
                painter.drawText(QRectF(0, y - 10, 60, 20), Qt::AlignRight | Qt::AlignVCenter,
                                 QString::number(min + (max - min) * t, 'g', 3));
            }
            if (cursor_ > 0) {
                painter.setPen(QPen(QColor("#8697A5"), 1, Qt::DashLine));
                painter.drawLine(QPointF(x(cursor_), plot.top()), QPointF(x(cursor_), plot.bottom()));
            }
        };
        axes(first, upper, tr("Loss"), low, high, qMax(1, qRound((high - low) / step)));
        if (has_metric) { axes(second, lower, tr("Validation %1").arg(name), 0, 1, lower.height() < 90 ? 2 : 4); }
        const auto key = [&](const QRect& box, const QString& title, QColor color, bool visible) {
            painter.setPen(QPen(visible ? color : QColor("#BAC6CF"), 2));
            painter.drawLine(box.left(), box.center().y(), box.left() + 15, box.center().y());
            painter.drawText(box.adjusted(20, 0, 0, 0), Qt::AlignLeft | Qt::AlignVCenter, title);
        };
        train_key_ = QRect(width() - 198, (top - 28) / 2, 76, 24);
        val_key_ = QRect(width() - 116, (top - 28) / 2, 110, 24);
        key(train_key_, tr("Train"), train, train_visible_);
        key(val_key_, tr("Validation"), val, val_visible_);
        const auto series = [&](QRectF plot, double min, double max, QColor color, auto read) {
            painter.setPen(QPen(color, 1.8, Qt::SolidLine, Qt::RoundCap));
            QPolygonF line;
            const auto flush = [&] {
                if (line.size() == 1) { painter.drawPoint(line.first()); }
                else if (!line.isEmpty()) { painter.drawPolyline(line); }
                line.clear();
            };
            for (const auto& pt : points_) {
                const std::optional<double> v = read(pt.result);
                if (!v || !std::isfinite(*v)) { flush(); continue; }
                line.append(QPointF(x(pt.epoch), plot.bottom() - plot.height() * (*v - min) / (max - min)));
            }
            flush();
        };
        if (train_visible_) { series(upper, low, high, train, [](const auto& r) { return r.loss; }); }
        if (val_visible_) { series(upper, low, high, val, [](const auto& r) { return r.validation_loss; }); }
        if (has_metric) { series(lower, 0, 1, metric, [](const auto& r) { return r.validation_metric; }); }
    }

private:
    int cursor_ = 0;
    QRect train_key_, val_key_;
    bool train_visible_ = true, val_visible_ = true;
    std::vector<TrainingProgress> points_;
};

namespace {

QString reading(const QString& caption, const QString& number = QStringLiteral("—")) {
    return QStringLiteral("<span style='font-size:12px;color:#5B7080;font-weight:400'>%1</span>"
                          "<br><span style='font-size:19px;color:#193641;font-weight:600'>%2</span>")
        .arg(caption.toHtmlEscaped(), number.toHtmlEscaped());
}

QLabel* title_label(const QString& text, QWidget* parent) {
    auto* label = new QLabel(text, parent);
    label->setProperty("sectionTitle", true);
    return label;
}

} // namespace

TrainingMonitor::TrainingMonitor(QWidget* parent) : QFrame(parent) {
    QFrame* monitor = this;
    monitor->setObjectName("embeddedTrainingMonitor");
    monitor->setProperty("sectionPanel", true);
    auto* monitor_layout = new QVBoxLayout(monitor);
    monitor_layout->setContentsMargins(12, 10, 12, 8);
    monitor_layout->setSpacing(8);
    auto* monitor_header = new QHBoxLayout;
    monitor_header->addWidget(title_label(tr("Training monitor"), monitor));
    state_ = new QLabel(tr("Idle"), monitor);
    state_->setObjectName("trainingRuntimeState");
    state_->setProperty("statusBadge", true);
    monitor_header->addStretch();
    monitor_header->addWidget(state_);
    stop = new QPushButton(tr("Stop"), monitor);
    stop->setObjectName("trainingStopButton");
    stop->setProperty("destructive", true);
    stop->setProperty("compact", true);
    stop->setToolTip(tr("Stop at an epoch boundary. A new run is discarded if it has no checkpoint."));
    stop->setEnabled(false);
    stop->hide();
    monitor_header->addWidget(stop);
    pause = new QPushButton(tr("Pause"), monitor);
    pause->setObjectName("trainingPauseButton");
    pause->setProperty("compact", true);
    pause->setToolTip(tr("Pause after the current epoch and keep the training state in memory."));
    pause->setEnabled(false);
    pause->hide();
    monitor_header->addWidget(pause);
    resume = new QPushButton(tr("Resume"), monitor);
    resume->setObjectName("trainingResumeButton");
    resume->setProperty("compact", true);
    resume->setToolTip(tr("Continue training from the latest completed epoch."));
    resume->setEnabled(false);
    resume->hide();
    monitor_header->addWidget(resume);
    monitor_layout->addLayout(monitor_header);
    auto* runtime_metrics = new QHBoxLayout;
    runtime_metrics->setContentsMargins(6, 4, 6, 4);
    runtime_metrics->setSpacing(12);
    epoch_ = new QLabel(reading(tr("Epoch")), monitor);
    loss_ = new QLabel(reading(tr("Train loss")), monitor);
    metric_ = new QLabel(reading(tr("Metric")), monitor);
    validation_loss_ = new QLabel(reading(tr("Val loss")), monitor);
    for (auto* value : {epoch_, loss_, validation_loss_, metric_}) {
        value->setProperty("runtimeMetric", true);
    }
    runtime_metrics->addWidget(epoch_, 1);
    runtime_metrics->addWidget(loss_, 1);
    runtime_metrics->addWidget(validation_loss_, 1);
    runtime_metrics->addWidget(metric_, 1);
    monitor_layout->addLayout(runtime_metrics);
    progress_ = new QProgressBar(monitor);
    progress_->setObjectName("trainingProgress");
    progress_->setRange(0, 100);
    progress_->setTextVisible(false);
    progress_->setFixedHeight(5);
    monitor_layout->addWidget(progress_);
    chart_ = new LossChart(monitor);
    chart_->setObjectName("embeddedLossChart");
    chart_->setMinimumHeight(260);
    monitor_layout->addWidget(chart_, 1);
    auto* log_bar = new QHBoxLayout;
    log_bar->addStretch();
    run_details = new QPushButton(tr("View training log"), monitor);
    run_details->setObjectName("trainingRunDetailsButton");
    run_details->setProperty("compact", true);
    run_details->setToolTip(
        tr("Open the training log in a separate window."));
    log_bar->addWidget(run_details);
    monitor_layout->addLayout(log_bar);

}

void TrainingMonitor::reset(const jocelin::model::ModelEntry* model) {
    chart_->reset(model);
}

void TrainingMonitor::set_state(const QString& state) {
    set_runtime_state(state_, state);
}

QString TrainingMonitor::state() const {
    return state_->property("runtimeState").toString();
}

void TrainingMonitor::restore(const jocelin::model::ModelEntry* model,
                              const jocelin::model::ModelEntry* selected, int epochs) {
    const QString status = model
        ? QString::fromStdString(jocelin::model::to_string(model->training_status))
        : QStringLiteral("idle");
    const int completed_epochs = model ? model->completed_epochs : 0;
    set_runtime_state(state_, status);
    epoch_->setText(reading(tr("Epoch"), QStringLiteral("%1 / %2").arg(completed_epochs).arg(epochs)));
    loss_->setText(model
        ? reading(tr("Train loss"), QString::number(model->training_loss, 'g', 5))
        : reading(tr("Train loss")));
    const auto* last = chart_->latest();
    const auto val = model && selected && selected->id == model->id && last && last->epoch == completed_epochs
        ? last->result.validation_loss : std::nullopt;
    validation_loss_->setText(val ? reading(tr("Val loss"), QString::number(*val, 'g', 5)) : reading(tr("Val loss")));
    metric_->setText(
        !model || model->metric_name.empty()
            ? reading(tr("Metric"))
            : reading(tr("Val %1").arg(QString::fromStdString(model->metric_name)),
                      QString::number(model->metric, 'g', 5)));
    progress_->setValue(epochs > 0
        ? qBound(0, completed_epochs * 100 / epochs, 100) : 0);
}

void TrainingMonitor::begin(const jocelin::model::ModelEntry* model, int epochs) {
    const int completed_epochs = model ? model->completed_epochs : 0;
    chart_->reset(model, completed_epochs);
    progress_->setValue(qBound(0, completed_epochs * 100 / std::max(1, epochs), 100));
    epoch_->setText(reading(tr("Epoch"), QStringLiteral("%1 / %2").arg(completed_epochs).arg(epochs)));
    loss_->setText(reading(tr("Train loss")));
    validation_loss_->setText(reading(tr("Val loss")));
    metric_->setText(reading(tr("Metric")));
    set_runtime_state(state_, QStringLiteral("running"));
}

void TrainingMonitor::update_progress(const TrainingProgress& value) {
    epoch_->setText(reading(tr("Epoch"), QStringLiteral("%1 / %2").arg(value.epoch).arg(value.total_epochs)));
    loss_->setText(reading(tr("Train loss"), QString::number(value.result.loss, 'g', 5)));
    validation_loss_->setText(value.result.validation_loss
        ? reading(tr("Val loss"), QString::number(*value.result.validation_loss, 'g', 5)) : reading(tr("Val loss")));
    const QString metric_value = value.result.validation_metric && std::isfinite(*value.result.validation_metric)
        ? QString::number(*value.result.validation_metric, 'g', 5) : QStringLiteral("—");
    metric_->setText(reading(tr("Val %1").arg(QString::fromStdString(value.result.validation_metric_name)), metric_value));
    progress_->setValue(value.total_epochs > 0
        ? qBound(0, value.epoch * 100 / value.total_epochs, 100) : 0);
    chart_->add_point(value);
}

} // namespace studio
