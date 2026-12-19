#include "common/ui/range_slider.h"
#include "modules/workflow/ui/dataset/dataset_import_dialog.h"

#include "common/ui/icon_provider.h"
#include "common/ui/image_preview.h"
#include "modules/workflow/application/dataset_import_service.h"
#include "modules/workflow/ui/dataset/dataset_item_model.h"

#include <QAbstractItemView>
#include <QCoreApplication>
#include <QDialogButtonBox>
#include <QDragEnterEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QtConcurrent/QtConcurrentRun>
#include <QFutureWatcher>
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
    images_->setUniformItemSizes(true);
    install_thumbnails(images_, 0, DatasetItemModel::ThumbnailRole);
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
    display_ = new ImagePreview(preview_);
    display_->height_ready = [this] {
        pseudocolor_->show();
        update_height_preview();
    };
    preview_column->addWidget(preview_, 1);
    QHBoxLayout* height_tools = new QHBoxLayout;
    const QString pseudocolor_label = QCoreApplication::translate("DatasetImportDialog", "Pseudocolor");
    pseudocolor_ = new QToolButton(this);
    pseudocolor_->setObjectName("datasetHeightPseudocolor");
    IconProvider::configure(pseudocolor_, "pseudocolor", pseudocolor_label);
    pseudocolor_->setCheckable(true);
    color_range_ = new RangeSlider(this);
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
    import_controls_ = {folder, files, replace, clear, path, add_path, buttons->button(QDialogButtonBox::Save)};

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
    if (importing_) {
        return;
    }
    importing_ = true;
    setAcceptDrops(false);
    for (QWidget* control : import_controls_) {
        control->setEnabled(false);
    }
    const QString previous = summary_->text();
    summary_->setText(tr("Importing..."));
    auto* watcher = new QFutureWatcher<DatasetImportResult>(this);
    connect(watcher, &QFutureWatcher<DatasetImportResult>::finished, this, [this, watcher, previous] {
        watcher->deleteLater();
        importing_ = false;
        setAcceptDrops(true);
        for (QWidget* control : import_controls_) {
            control->setEnabled(true);
        }
        DatasetImportResult imported = watcher->result();
        if (!imported.error.isEmpty()) {
            summary_->setText(previous);
            QMessageBox::warning(this, tr("Dataset import"), imported.error);
            return;
        }
        working_ = std::move(imported.config);
        refresh();
        summary_->setToolTip(tr("Added %1; skipped %2 duplicate(s)")
                                 .arg(imported.added).arg(imported.duplicate));
    });
    static QThreadPool pool;
    pool.setMaxThreadCount(1);
    watcher->setFuture(QtConcurrent::run(&pool, [current = working_, paths, append] {
        try {
            return DatasetImportService::import_paths(current, paths, append);
        } catch (const std::exception& error) {
            DatasetImportResult failed;
            failed.error = QString::fromUtf8(error.what());
            return failed;
        }
    }));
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
    if (valid) {
        display_->load(path, tr("Cannot decode this file"));
    } else {
        preview_->setText(tr("Cannot decode this file"));
    }
}

void DatasetImportDialog::clear_preview() {
    display_->clear();
    pseudocolor_->hide();
    color_range_->hide();
}

void DatasetImportDialog::update_height_preview() {
    const bool enabled = pseudocolor_->isChecked();
    color_range_->setVisible(enabled);
    display_->set_color(enabled, color_range_->low(), color_range_->high());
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
