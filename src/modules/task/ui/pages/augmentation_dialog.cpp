#include "modules/task/ui/pages/augmentation_dialog.h"
#include "common/ui/image_preview.h"
#include "common/ui/range_slider.h"
#include <augmentation/effects.h>
#include <opencv2/imgproc.hpp>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFutureWatcher>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSlider>
#include <QTreeWidget>
#include <QVariantAnimation>
#include <QVBoxLayout>
#include <cmath>
#include <algorithm>

namespace studio {
using Catalog = jocelin::config::AugmentCatalog;
using Intervals = std::vector<jocelin::geo::Interval>;

static QString title_from_id(const std::string& id) {
    if (id == "illumination") { return QObject::tr("Uneven illumination"); }
    if (id == "rotate") { return QObject::tr("Rotation"); }
    if (id == "flip_horizontal") { return QObject::tr("Horizontal flip"); }
    if (id == "flip_vertical") { return QObject::tr("Vertical flip"); }
    if (id == "translate") { return QObject::tr("Translation"); }
    if (id == "noise_std") { return QObject::tr("Standard deviation"); }
    if (id == "blur_sigma") { return QObject::tr("Blur strength"); }
    if (id == "motion_length") { return QObject::tr("Length (px)"); }
    if (id == "rotation_ranges") { return QObject::tr("Angle range"); }
    QString result = QString::fromStdString(id).replace('_', ' ');
    if (!result.isEmpty()) { result[0] = result[0].toUpper(); }
    return result;
}

class AugmentationCanvas final : public QWidget {
public:
    QImage original, after;
    QString name;
    QRect area;
    double split = 0.5;

    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        painter.fillRect(rect(), QColor("#20252B"));
        if (original.isNull()) { return; }
        area = QRect(QPoint(), original.size().scaled(size(), Qt::KeepAspectRatio));
        area.moveCenter(rect().center());
        const int x = area.left() + qRound(area.width() * split);
        painter.setRenderHint(QPainter::SmoothPixmapTransform);
        painter.drawImage(area, original);
        painter.setClipRect(QRect(x, 0, width() - x, height()));
        painter.drawImage(area, after);
        painter.setClipping(false);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(QPen(QColor(0, 0, 0, 90), 3));
        painter.drawLine(x, area.top(), x, area.bottom());
        painter.setPen(Qt::white);
        painter.drawLine(x, area.top(), x, area.bottom());
        const QPoint center(x, area.center().y());
        painter.setBrush(Qt::white);
        painter.drawEllipse(center, 13, 13);
        painter.setPen(QPen(QColor("#263643"), 1.6));
        for (int side : {-1, 1}) {
            const QPoint tip = center + QPoint(side * 7, 0);
            painter.drawLine(tip, center + QPoint(side * 3, -4));
            painter.drawLine(tip, center + QPoint(side * 3, 4));
        }
        const auto label = [&](const QString& text, bool right) {
            const int w = fontMetrics().horizontalAdvance(text) + 20;
            const QRect box(right ? width() - w - 12 : 12, 12, w, fontMetrics().height() + 10);
            painter.setPen(Qt::NoPen);
            painter.setBrush(QColor(20, 27, 35, 190));
            painter.drawRoundedRect(box, 4, 4);
            painter.setPen(Qt::white);
            painter.drawText(box, Qt::AlignCenter, text);
        };
        label(tr("Original"), false);
        label(name, true);
    }

    void mousePressEvent(QMouseEvent* event) override { mouseMoveEvent(event); }
    void mouseMoveEvent(QMouseEvent* event) override {
        if ((event->buttons() & Qt::LeftButton) && area.width() > 0) {
            split = qBound(0., double(event->x() - area.left()) / area.width(), 1.);
            update();
        }
    }
};

// A continuous illustration of the configured interval, independent of training draws.
void AugmentationDialog::show_effect(double amount, int interval) {
    if (canvas_->original.isNull() || selected_.empty()) { return; }
    const QImage& original = canvas_->original;
    const cv::Mat src(original.height(), original.width(), CV_8UC3,
                      const_cast<uchar*>(original.constBits()), original.bytesPerLine());
    const auto& a = draft_;
    const auto& id = selected_;
    const auto range = [&](const Intervals& ranges) {
        const auto& r = ranges.at(qBound(0, interval, int(ranges.size()) - 1));
        return r.low + amount * (r.high - r.low);
    };
    cv::Mat out;
    if (id == "flip_horizontal" || id == "flip_vertical") {
        cv::flip(src, out, id == "flip_horizontal" ? 1 : 0);
    } else if (id == "brightness") {
        src.convertTo(out, -1, 1, (2 * amount - 1) * a.brightness_delta * 255);
    } else if (id == "contrast") {
        const cv::Scalar mean = cv::mean(src);
        const double factor = range(a.contrast_ranges);
        src.convertTo(out, -1, factor, (1 - factor) * (mean[0] + mean[1] + mean[2]) / 3);
    } else if (id == "gaussian_noise") {
        cv::Mat noise(src.size(), CV_16SC3);
        cv::RNG(1).fill(noise, cv::RNG::NORMAL, cv::Scalar::all(255 * a.noise_mean),
                        cv::Scalar::all(255 * a.noise_std * amount));
        cv::add(src, noise, out, cv::noArray(), CV_8U);
    } else if (id == "rotate" || id == "translate" || id == "scale" || id == "crop" || id == "shear") {
        const cv::Point2f center((src.cols - 1) / 2.f, (src.rows - 1) / 2.f);
        const double scale = id == "scale" ? range(a.scale_ranges)
            : id == "crop" ? 1 / (1 - amount * a.crop_ratio) : 1;
        cv::Mat matrix = cv::getRotationMatrix2D(center, id == "rotate" ? range(a.rotation_ranges) : 0, scale);
        if (id == "translate") {
            matrix.at<double>(0, 2) = (2 * amount - 1) * a.translate_ratio * src.cols;
        } else if (id == "shear") {
            const double slope = std::tan((2 * amount - 1) * a.shear_degrees * CV_PI / 180);
            matrix.at<double>(0, 1) = slope;
            matrix.at<double>(0, 2) = -slope * center.y;
        }
        cv::warpAffine(src, out, matrix, src.size());
    } else {
        double strength = 0;
        if (id == "gamma") { strength = range(a.gamma_ranges); }
        if (id == "saturation") { strength = range(a.saturation_ranges); }
        if (id == "downscale") { strength = range(a.downscale_ranges); }
        if (id == "hue") { strength = (2 * amount - 1) * a.hue_delta; }
        if (id == "illumination") { strength = amount * a.illumination_delta; }
        if (id == "gaussian_blur") { strength = amount * a.blur_sigma; }
        if (id == "motion_blur") { strength = 1 + amount * (a.motion_length - 1); }
        if (id == "impulse_noise") { strength = amount * a.impulse_ratio; }
        cv::Mat rgb;
        src.convertTo(rgb, CV_32F, 1. / 255);
        jocelin::augmentation::image_effect(rgb, id, strength).convertTo(out, CV_8U, 255);
    }
    canvas_->after = QImage(out.data, out.cols, out.rows, int(out.step), QImage::Format_RGB888).copy();
    canvas_->update();
}

void AugmentationDialog::demonstrate() {
    animation_->stop();
    canvas_->name = title_from_id(selected_);
    if (canvas_->original.isNull()) { return; }
    if (selected_ == "flip_horizontal" || selected_ == "flip_vertical") {
        show_effect(1);
    } else {
        int loops = 1;
        for (const auto& op : descriptors_) {
            if (op.id == selected_ && !op.parameters.empty()) {
                const auto value = Catalog::parameter_value(draft_, selected_, op.parameters.front().id);
                if (const auto* ranges = std::get_if<Intervals>(&value)) {
                    loops = int(ranges->size());
                }
                break;
            }
        }
        animation_->setLoopCount(loops);
        animation_->start();
    }
}

static QDoubleSpinBox* number_box(const jocelin::config::AugmentParameterDescriptor& param,
                                  double value) {
    auto* box = new QDoubleSpinBox;
    box->setButtonSymbols(QAbstractSpinBox::NoButtons);
    box->setDecimals(param.decimals);
    box->setRange(param.minimum, param.maximum);
    box->setSingleStep(param.step);
    box->setKeyboardTracking(false);
    box->setValue(value);
    box->setAlignment(Qt::AlignRight);
    if (param.id == "rotation_ranges" || param.id == "shear_degrees") { box->setSuffix("°"); }
    box->setObjectName(QString::fromStdString(param.id));
    return box;
}

static QSlider* slider_for(QDoubleSpinBox* box) {
    auto* slider = new QSlider(Qt::Horizontal);
    slider->setRange(0, qRound((box->maximum() - box->minimum()) / box->singleStep()));
    slider->setValue(qRound((box->value() - box->minimum()) / box->singleStep()));
    QObject::connect(slider, &QSlider::valueChanged, box, [box](int position) {
        box->setValue(box->minimum() + position * box->singleStep());
    });
    QObject::connect(box, qOverload<double>(&QDoubleSpinBox::valueChanged), slider, [box, slider](double value) {
        const QSignalBlocker block(slider);
        slider->setValue(qRound((value - box->minimum()) / box->singleStep()));
    });
    return slider;
}

AugmentationDialog::AugmentationDialog(jocelin::config::ToolType task,
    const jocelin::config::Augment& current, QWidget* parent, const QString& sample)
    : QDialog(parent), task_(task), draft_(current), descriptors_(Catalog::describe(task)) {
    setObjectName("trainingAugmentationDialog");
    setWindowTitle(tr("Data Augmentation"));
    setWindowFlag(Qt::WindowContextHelpButtonHint, false);
    resize(1040, 680);
    setMinimumSize(760, 480);
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(16, 16, 16, 12);
    root->setSpacing(12);
    auto* columns = new QHBoxLayout;
    columns->setSpacing(16);
    root->addLayout(columns, 1);
    auto* left = new QWidget;
    left->setFixedWidth(300);
    columns->addWidget(left);
    auto* config = new QVBoxLayout(left);
    config->setContentsMargins(0, 0, 0, 0);
    auto* heading = new QHBoxLayout;
    heading->addWidget(new QLabel(tr("Probability")));
    probability_ = number_box(Catalog::probability_descriptor(), current.probability);
    probability_->setObjectName("augmentationProbability");
    heading->addWidget(slider_for(probability_), 1);
    heading->addWidget(probability_);
    config->addLayout(heading);
    connect(probability_, qOverload<double>(&QDoubleSpinBox::valueChanged), this,
            [this](double value) { draft_.probability = float(value); });
    operations_ = new QTreeWidget;
    operations_->setObjectName("augmentationOperatorCatalog");
    operations_->setHeaderHidden(true);
    operations_->setRootIsDecorated(false);
    operations_->setIndentation(0);
    operations_->setItemsExpandable(false);
    operations_->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    operations_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    config->addWidget(operations_);
    QTreeWidgetItem* first = nullptr;
    for (const std::string group : {"Geometry", "Color", "Noise"}) {
        auto* header = new QTreeWidgetItem(operations_);
        header->setText(0, group == "Geometry" ? tr("Geometry") :
            group == "Color" ? tr("Light & Color") : tr("Blur & Noise"));
        header->setFlags(Qt::NoItemFlags);
        QFont font = header->font(0);
        font.setWeight(QFont::DemiBold);
        header->setFont(0, font);
        header->setForeground(0, QColor("#536675"));
        header->setBackground(0, QColor("#F2F5F7"));
        header->setSizeHint(0, QSize(0, 34));
        for (const auto& op : descriptors_) {
            if (op.group != group) { continue; }
            auto* item = new QTreeWidgetItem(operations_);
            item->setText(0, title_from_id(op.id));
            item->setData(0, Qt::UserRole, QString::fromStdString(op.id));
            item->setCheckState(0, Catalog::enabled(current, op.id) ? Qt::Checked : Qt::Unchecked);
            item->setSizeHint(0, QSize(0, 31));
            if (!first || (item->checkState(0) == Qt::Checked && first->checkState(0) != Qt::Checked)) {
                first = item;
            }
        }
    }

    auto* right = new QVBoxLayout;
    columns->addLayout(right, 1);
    auto* bar = new QHBoxLayout;
    bar->addWidget(new QLabel(tr("Preview")));
    bar->addStretch();
    auto* source = new QComboBox;
    source->setObjectName("augmentationImageSource");
    source->addItem(tr("Built-in sample"), ":/studio/pcb.png");
    if (!sample.isEmpty()) { source->addItem(tr("Dataset sample"), sample); }
    bar->addWidget(source);
    right->addLayout(bar);
    canvas_ = new AugmentationCanvas;
    canvas_->setObjectName("augmentationCanvas");
    canvas_->setCursor(Qt::SplitHCursor);
    right->addWidget(canvas_, 1);
    animation_ = new QVariantAnimation(this);
    animation_->setDuration(750);
    animation_->setStartValue(0.);
    animation_->setEndValue(1.);
    connect(animation_, &QVariantAnimation::valueChanged, this, [this](const QVariant& value) {
        const double progress = value.toDouble();
        const int interval = animation_->currentLoop();
        show_effect(progress, interval);
    });
    auto* watcher = new QFutureWatcher<QImage>(this);
    const auto load = [source, watcher] {
        source->setEnabled(false);
        watcher->setFuture(load_preview_image(source->currentData().toString(), QSize(800, 800)));
    };
    connect(watcher, &QFutureWatcher<QImage>::finished, this, [this, source, watcher] {
        source->setEnabled(true);
        const QImage image = watcher->result();
        if (image.isNull()) {
            if (source->currentIndex() != 0) {
                QSignalBlocker block(source);
                source->setCurrentIndex(0);
            }
            QMessageBox::warning(this, tr("Preview"), tr("Could not read the sample image."));
            return;
        }
        canvas_->original = image.convertToFormat(QImage::Format_RGB888);
        demonstrate();
    });
    connect(source, qOverload<int>(&QComboBox::currentIndexChanged), this, load);
    load();

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Reset | QDialogButtonBox::Apply |
                                         QDialogButtonBox::Cancel);
    buttons->button(QDialogButtonBox::Apply)->setObjectName("augmentationApply");
    buttons->button(QDialogButtonBox::Apply)->setProperty("primary", true);
    connect(buttons->button(QDialogButtonBox::Apply), &QPushButton::clicked, this, [this] { apply(); });
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(buttons->button(QDialogButtonBox::Reset), &QPushButton::clicked, this, [this] {
        draft_ = {};
        probability_->setValue(draft_.probability);
        const QSignalBlocker block(operations_);
        for (int i = 0; i < operations_->topLevelItemCount(); ++i) {
            auto* item = operations_->topLevelItem(i);
            if (item->data(0, Qt::UserRole).isValid()) { item->setCheckState(0, Qt::Unchecked); }
        }
        render_parameters(selected_);
    });
    root->addWidget(buttons);
    connect(operations_, &QTreeWidget::itemChanged, this, [this](QTreeWidgetItem* item) {
        const QString id = item->data(0, Qt::UserRole).toString();
        if (!id.isEmpty()) {
            Catalog::set_enabled(draft_, id.toStdString(), item->checkState(0) == Qt::Checked);
            operations_->setCurrentItem(item);
        }
    });
    connect(operations_, &QTreeWidget::currentItemChanged, this, [this](QTreeWidgetItem* item) {
        if (item && item->data(0, Qt::UserRole).isValid()) {
            render_parameters(item->data(0, Qt::UserRole).toString().toStdString());
        }
    });
    operations_->setCurrentItem(first);
}

void AugmentationDialog::render_parameters(const std::string& id) {
    const QSignalBlocker block(operations_);
    if (editor_ && operations_->currentItem() == editor_) { operations_->setCurrentItem(editor_->parent()); }
    delete editor_;
    editor_ = nullptr;
    selected_ = id;
    demonstrate();
    const auto op = std::find_if(descriptors_.begin(), descriptors_.end(),
                                 [&](const auto& d) { return d.id == id; });
    if (op == descriptors_.end() || op->parameters.empty()) { return; }
    QTreeWidgetItem* owner = operations_->currentItem();
    if (owner && owner->parent()) { owner = owner->parent(); }
    if (!owner || owner->data(0, Qt::UserRole).toString().toStdString() != id) { return; }
    editor_ = new QTreeWidgetItem(owner);
    editor_->setFlags(Qt::ItemIsEnabled);
    auto* editor = new QWidget;
    auto* layout = new QVBoxLayout(editor);
    layout->setContentsMargins(22, 6, 12, 10);
    for (const auto& param : op->parameters) {
        if (param.id == "noise_mean") { continue; }
        const auto value = Catalog::parameter_value(draft_, id, param.id);
        if (const double* scalar = std::get_if<double>(&value)) {
            auto* row = new QHBoxLayout;
            auto* box = number_box(param, *scalar);
            row->addWidget(new QLabel(title_from_id(param.id)));
            row->addStretch();
            row->addWidget(box);
            layout->addLayout(row);
            layout->addWidget(slider_for(box));
            connect(box, qOverload<double>(&QDoubleSpinBox::valueChanged), editor,
                    [this, id, key = param.id](double number) {
                animation_->stop();
                Catalog::set_parameter_value(draft_, id, key, number, true);
                show_effect(1);
            });
            continue;
        }
        const auto ranges = std::get<Intervals>(value);
        layout->addWidget(new QLabel(title_from_id(param.id)));
        const double span = param.maximum - param.minimum;
        for (int i = 0; i < int(ranges.size()); ++i) {
            auto* low = number_box(param, ranges[i].low);
            auto* high = number_box(param, ranges[i].high);
            auto* row = new QHBoxLayout;
            row->addWidget(low);
            row->addStretch();
            row->addWidget(high);
            layout->addLayout(row);
            auto* slider = new RangeSlider(editor, qRound(span / param.step));
            layout->addWidget(slider);
            const auto sync = [=] {
                slider->setRangeValues((low->value() - param.minimum) / span,
                                       (high->value() - param.minimum) / span);
            };
            sync();
            slider->range_changed = [=] {
                if (slider->lowActive()) { low->setValue(param.minimum + span * slider->low()); }
                else { high->setValue(param.minimum + span * slider->high()); }
            };
            for (QDoubleSpinBox* box : {low, high}) {
                connect(box, qOverload<double>(&QDoubleSpinBox::valueChanged), editor, [=] {
                    animation_->stop();
                    if (low->value() > high->value()) {
                        QSignalBlocker guard(box);
                        box->setValue(box == low ? high->value() : low->value());
                    }
                    sync();
                    auto next = std::get<Intervals>(Catalog::parameter_value(draft_, id, param.id));
                    next[i] = {low->value(), high->value()};
                    Catalog::set_parameter_value(draft_, id, param.id, next, true);
                    show_effect(box == low ? 0 : 1, i);
                });
            }
            if (ranges.size() > 1) {
                auto* remove = new QPushButton("−");
                remove->setFixedWidth(26);
                row->addWidget(remove);
                connect(remove, &QPushButton::clicked, editor, [this, id, key = param.id, ranges, i]() mutable {
                    auto next = ranges;
                    next.erase(next.begin() + i);
                    Catalog::set_parameter_value(draft_, id, key, next);
                    render_parameters(id);
                });
            }
        }
        auto* add = new QPushButton(tr("+ Add range"));
        layout->addWidget(add);
        connect(add, &QPushButton::clicked, editor, [this, id, key = param.id, ranges] {
            auto next = ranges;
            next.push_back(next.back());
            Catalog::set_parameter_value(draft_, id, key, next);
            render_parameters(id);
        });
    }
    editor_->setSizeHint(0, QSize(0, layout->sizeHint().height()));
    operations_->setItemWidget(editor_, 0, editor);
    owner->setExpanded(true);
    operations_->scrollToItem(editor_);
}

void AugmentationDialog::apply() {
    try {
        jocelin::config::AugmentCatalog::validate(draft_, task_);
        accept();
    } catch (const std::exception& error) {
        QMessageBox::warning(this, tr("Invalid augmentation"),
                             QString::fromUtf8(error.what()));
    }
}

} // namespace studio
