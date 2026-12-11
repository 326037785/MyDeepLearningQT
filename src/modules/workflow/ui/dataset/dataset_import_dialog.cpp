#include "modules/workflow/ui/dataset/dataset_import_dialog.h"

#include "common/ui/icon_provider.h"
#include "modules/workflow/application/dataset_import_service.h"
#include "modules/workflow/ui/dataset/dataset_item_model.h"

#include <opencv2/imgproc.hpp>

#include <QAbstractItemView>
#include <QCoreApplication>
#include <QDialogButtonBox>
#include <QDragEnterEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QImageReader>
#include <QItemSelectionModel>
#include <QKeyEvent>
#include <QLabel>
#include <QListView>
#include <QLineEdit>
#include <QMessageBox>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QPixmap>
#include <QPoint>
#include <QPushButton>
#include <QScreen>
#include <QStyle>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>
#include <QWhatsThis>

#include <functional>

namespace studio {

class HeightColorRangeSlider final : public QWidget {
public:
    explicit HeightColorRangeSlider(QWidget* parent) : QWidget(parent) {
        setFixedHeight(24);
        setMinimumWidth(96);
        setFocusPolicy(Qt::StrongFocus);
    }

    double low() const { return double(low_) / max_position; }
    double high() const { return double(high_) / max_position; }
    std::function<void()> range_changed;

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const int y = height() / 2;
        const int left = position(low_);
        const int right = position(high_);
        const QColor accent = palette().color(QPalette::Highlight);
        painter.setPen(QPen(palette().color(QPalette::Mid), 3, Qt::SolidLine, Qt::RoundCap));
        painter.drawLine(position(0), y, position(max_position), y);
        painter.setPen(QPen(accent, 3, Qt::SolidLine, Qt::RoundCap));
        painter.drawLine(left, y, right, y);

        painter.setBrush(palette().color(QPalette::Base));
        painter.setPen(QPen(palette().color(QPalette::Text), 1));
        painter.drawEllipse(QPoint(left, y), handle_radius, handle_radius);
        painter.drawEllipse(QPoint(right, y), handle_radius, handle_radius);
        if (hasFocus()) {
            painter.setPen(QPen(accent, 2));
            painter.drawEllipse(QPoint(low_active_ ? left : right, y), handle_radius, handle_radius);
        }
    }

    void mousePressEvent(QMouseEvent* event) override {
        if (event->button() != Qt::LeftButton) {
            return;
        }
        const int x = event->pos().x();
        const int left = position(low_);
        const int right = position(high_);
        low_active_ = left == right ? x <= left : qAbs(x - left) <= qAbs(x - right);
        const int offset = x - (low_active_ ? left : right);
        drag_offset_ = qAbs(offset) <= handle_radius ? offset : 0;
        choose_overlapping_handle_ = left == right && qAbs(offset) <= handle_radius;
        move_handle(value_at(x - drag_offset_));
        update();
    }

    void mouseMoveEvent(QMouseEvent* event) override {
        if (!(event->buttons() & Qt::LeftButton)) {
            return;
        }
        const int value = value_at(event->pos().x() - drag_offset_);
        if (choose_overlapping_handle_ && value != low_) {
            low_active_ = value < low_;
            choose_overlapping_handle_ = false;
        }
        move_handle(value);
    }

    void keyPressEvent(QKeyEvent* event) override {
        switch (event->key()) {
        case Qt::Key_Space:
            low_active_ = !low_active_;
            update();
            break;
        case Qt::Key_Left:
            move_handle((low_active_ ? low_ : high_) - 1);
            break;
        case Qt::Key_Right:
            move_handle((low_active_ ? low_ : high_) + 1);
            break;
        default:
            QWidget::keyPressEvent(event);
        }
    }

private:
    static constexpr int max_position = 255;
    static constexpr int handle_radius = 6;
    static constexpr int margin = handle_radius + 3;

    int track_span() const { return qMax(1, width() - 2 * margin - 1); }
    int position(int value) const {
        return margin + QStyle::sliderPositionFromValue(0, max_position, value, track_span());
    }
    int value_at(int x) const {
        return QStyle::sliderValueFromPosition(0, max_position, x - margin, track_span());
    }

    void move_handle(int value) {
        int& selected = low_active_ ? low_ : high_;
        const int bounded = low_active_ ? qBound(0, value, high_) : qBound(low_, value, max_position);
        if (selected == bounded) {
            return;
        }
        selected = bounded;
        update();
        if (range_changed) {
            range_changed();
        }
    }

    int low_ = 0;
    int high_ = max_position;
    int drag_offset_ = 0;
    bool low_active_ = true;
    bool choose_overlapping_handle_ = false;
};

DatasetImportDialog::DatasetImportDialog(const DatasetConfig& current, QWidget* parent)
    : QDialog(parent), working_(current) {
    setObjectName("datasetImportDialog");
    setWindowTitle(tr("Dataset resources"));
    setAcceptDrops(true);
    const QRect available = screen() ? screen()->availableGeometry() : QRect(0, 0, 1024, 700);
    resize(qMin(920, available.width() - 48), qMin(620, available.height() - 48));

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(16, 16, 16, 12);
    root->setSpacing(10);
    QHBoxLayout* title_row = new QHBoxLayout;
    QLabel* title = new QLabel(tr("Dataset image resources"), this);
    title->setProperty("heading", true);
    QToolButton* help = new QToolButton(this);
    help->setObjectName("datasetImportHelp");
    help->setIcon(style()->standardIcon(QStyle::SP_MessageBoxQuestion));
    help->setAutoRaise(true);
    help->setAccessibleName(tr("Dataset resources help"));
    help->setToolTip(
        QStringLiteral("<p>%1</p>").arg(
            tr("Import a folder, multiple images, or drop files here. Import is independent of Task nodes; task-specific labels are validated only when training or inference starts.").toHtmlEscaped()));
    help->setWhatsThis(help->toolTip());
    connect(help, &QToolButton::clicked, this, [help] {
        QWhatsThis::showText(help->mapToGlobal(QPoint(0, help->height())), help->whatsThis(), help);
    });
    title_row->addWidget(title);
    title_row->addStretch();
    title_row->addWidget(help);
    root->addLayout(title_row);

    auto* path_row = new QHBoxLayout;
    auto* path = new QLineEdit(this);
    path->setObjectName("datasetImportPathEdit");
    path->setPlaceholderText(tr("Paste an image or folder path"));
    auto* add_path = new QPushButton(tr("Add path"), this);
    add_path->setObjectName("datasetAddPathButton");
    path_row->addWidget(path, 1);
    path_row->addWidget(add_path);
    root->addLayout(path_row);

    auto* actions = new QHBoxLayout;
    auto* folder = new QPushButton(tr("Add folder..."), this);
    folder->setObjectName("datasetAddFolderButton");
    auto* files = new QPushButton(tr("Add images..."), this);
    files->setObjectName("datasetAddImagesButton");
    auto* replace = new QPushButton(tr("Replace from folder..."), this);
    auto* clear = new QPushButton(tr("Clear"), this);
    clear->setObjectName("datasetClearButton");
    actions->addWidget(folder);
    actions->addWidget(files);
    actions->addWidget(replace);
    actions->addWidget(clear);
    actions->addStretch();
    summary_ = new QLabel(this);
    summary_->setProperty("muted", true);
    actions->addWidget(summary_);
    root->addLayout(actions);

    auto* content = new QHBoxLayout;
    content->setSpacing(12);
    model_ = new DatasetItemModel(this);
    images_ = new QListView(this);
    images_->setObjectName("datasetImportImageList");
    images_->setModel(model_);
    images_->setViewMode(QListView::IconMode);
    images_->setIconSize(QSize(104, 78));
    images_->setGridSize(QSize(144, 118));
    images_->setResizeMode(QListView::Adjust);
    images_->setSelectionMode(QAbstractItemView::SingleSelection);
    images_->setWordWrap(true);
    content->addWidget(images_, 3);

    auto* preview_column = new QVBoxLayout;
    preview_ = new QLabel(tr("Select an image to preview"), this);
    preview_->setObjectName("datasetImportPreview");
    preview_->setAlignment(Qt::AlignCenter);
    preview_->setMinimumSize(220, 180);
    preview_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
    preview_->setProperty("imagePreview", true);
    preview_->installEventFilter(this);
    preview_column->addWidget(preview_, 1);
    QHBoxLayout* height_tools = new QHBoxLayout;
    const QString pseudocolor_label = QCoreApplication::translate("DatasetImportDialog", "Pseudocolor");
    pseudocolor_ = new QToolButton(this);
    pseudocolor_->setObjectName("datasetHeightPseudocolor");
    IconProvider::configure(pseudocolor_, "pseudocolor", pseudocolor_label);
    pseudocolor_->setCheckable(true);
    color_range_ = new HeightColorRangeSlider(this);
    color_range_->setObjectName("datasetHeightColorRange");
    color_range_->setAccessibleName(QCoreApplication::translate("DatasetImportDialog", "Pseudocolor range"));
    height_tools->addWidget(pseudocolor_, 0, Qt::AlignLeft | Qt::AlignVCenter);
    height_tools->addWidget(color_range_, 1);
    preview_column->addLayout(height_tools);
    detail_ = new QLabel(this);
    detail_->setWordWrap(true);
    detail_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    detail_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    preview_column->addWidget(detail_);
    content->addLayout(preview_column, 2);
    root->addLayout(content, 1);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, this);
    buttons->button(QDialogButtonBox::Save)->setText(tr("Apply"));
    root->addWidget(buttons);

    connect(folder, &QPushButton::clicked, this, [this] { choose_folder(); });
    connect(files, &QPushButton::clicked, this, [this] { choose_files(); });
    connect(replace, &QPushButton::clicked, this, [this] {
        const QString path = QFileDialog::getExistingDirectory(
            this, tr("Replace dataset from folder"), {},
            QFileDialog::ShowDirsOnly | QFileDialog::DontUseNativeDialog);
        if (!path.isEmpty()) import_paths({path}, false);
    });
    connect(clear, &QPushButton::clicked, this, [this] {
        working_ = DatasetImportService::cleared(working_);
        refresh();
    });
    const auto add_entered_path = [this, path] {
        const QString source = path->text().trimmed();
        if (!source.isEmpty()) import_paths({source}, true);
    };
    connect(add_path, &QPushButton::clicked, this, add_entered_path);
    connect(path, &QLineEdit::returnPressed, this, add_entered_path);
    connect(images_->selectionModel(), &QItemSelectionModel::currentChanged,
            this, &DatasetImportDialog::show_preview);
    connect(pseudocolor_, &QToolButton::toggled, this, &DatasetImportDialog::update_height_preview);
    color_range_->range_changed = [this] { update_height_preview(); };
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    refresh();
}

void DatasetImportDialog::choose_folder() {
    const QString path = QFileDialog::getExistingDirectory(
        this, tr("Add image folder"), {},
        QFileDialog::ShowDirsOnly | QFileDialog::DontUseNativeDialog);
    if (!path.isEmpty()) import_paths({path}, true);
}

void DatasetImportDialog::choose_files() {
    const QStringList paths = QFileDialog::getOpenFileNames(
        this, tr("Add images"), {}, tr("Images and files (*.*)"));
    if (!paths.isEmpty()) {
        import_paths(paths, true);
    }
}

void DatasetImportDialog::import_paths(const QStringList& paths, bool append) {
    const auto imported = DatasetImportService::import_paths(working_, paths, append);
    if (!imported.error.isEmpty()) {
        QMessageBox::warning(this, tr("Dataset import"), imported.error);
        return;
    }
    working_ = imported.config;
    refresh();
    summary_->setToolTip(tr("Added %1; skipped %2 duplicate(s)")
                             .arg(imported.added).arg(imported.duplicate));
}

void DatasetImportDialog::refresh() {
    model_->set_config(working_);
    int valid = 0;
    for (const auto& item : working_.items) valid += item.valid ? 1 : 0;
    summary_->setText(tr("%1 valid · %2 failed").arg(valid).arg(working_.items.size() - valid));
    clear_preview();
    preview_->setText(working_.items.empty() ? tr("Drop images or choose a source") : tr("Select an image to preview"));
    detail_->clear();
}

void DatasetImportDialog::show_preview(const QModelIndex& index) {
    clear_preview();
    if (!index.isValid()) {
        detail_->clear();
        preview_->setText(tr("Select an image to preview"));
        return;
    }
    const QString path = index.data(DatasetItemModel::PathRole).toString();
    const bool valid = index.data(DatasetItemModel::ValidRole).toBool();
    detail_->setText(valid ? path : path + "\n" + index.data(DatasetItemModel::ErrorRole).toString());
    const std::string source = path.toStdString();
    if (jocelin::processor::is_height_tiff_path(source)) {
        const cv::Mat height = jocelin::processor::read_height_image_tiff(source);
        if (!height.empty()) {
            detail_->setText(path);
            height_preview_ = jocelin::processor::NormalizedHeightImage(height);
            pseudocolor_->show();
            update_height_preview();
            return;
        }
    } else if (valid) {
        QImageReader reader(path);
        reader.setAutoTransform(true);
        preview_image_ = reader.read();
        if (!preview_image_.isNull()) {
            update_preview_pixmap();
            return;
        }
    }
    preview_->setText(tr("Cannot decode this file"));
}

void DatasetImportDialog::clear_preview() {
    height_preview_ = {};
    preview_image_ = {};
    pseudocolor_->hide();
    color_range_->hide();
    preview_->clear();
}

void DatasetImportDialog::update_height_preview() {
    if (height_preview_.values.empty()) {
        return;
    }

    const bool color_enabled = pseudocolor_->isChecked();
    color_range_->setVisible(color_enabled);
    cv::Mat rgba;
    if (color_enabled) {
        const cv::Mat bgr = jocelin::processor::PseudocolorHeightImage(
            height_preview_, color_range_->low(), color_range_->high());
        cv::cvtColor(bgr, rgba, cv::COLOR_BGR2RGBA);
    } else {
        cv::Mat gray;
        height_preview_.values.convertTo(gray, CV_8U, 255.0);
        cv::cvtColor(gray, rgba, cv::COLOR_GRAY2RGBA);
    }
    cv::insertChannel(height_preview_.valid_mask, rgba, 3);
    preview_image_ = QImage(rgba.data, rgba.cols, rgba.rows, QImage::Format_RGBA8888).copy();
    update_preview_pixmap();
}

void DatasetImportDialog::update_preview_pixmap() {
    if (!preview_image_.isNull()) {
        preview_->setPixmap(QPixmap::fromImage(preview_image_.scaled(
            preview_->contentsRect().size(), Qt::KeepAspectRatio, Qt::SmoothTransformation)));
    }
}

bool DatasetImportDialog::eventFilter(QObject* watched, QEvent* event) {
    if (watched == preview_ && event->type() == QEvent::Resize) {
        update_preview_pixmap();
    }
    return QDialog::eventFilter(watched, event);
}

void DatasetImportDialog::dragEnterEvent(QDragEnterEvent* event) {
    if (event->mimeData()->hasUrls()) event->acceptProposedAction();
}

void DatasetImportDialog::dropEvent(QDropEvent* event) {
    QStringList paths;
    for (const QUrl& url : event->mimeData()->urls())
        if (url.isLocalFile()) paths.push_back(url.toLocalFile());
    if (!paths.isEmpty()) {
        import_paths(paths, true);
        event->acceptProposedAction();
    }
}

} // namespace studio
