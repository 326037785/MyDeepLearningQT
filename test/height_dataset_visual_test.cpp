#include "common/ui/ui_theme.h"
#include "modules/workflow/application/dataset_import_service.h"
#include "modules/workflow/ui/dataset/dataset_import_dialog.h"
#include "modules/workflow/ui/dataset/dataset_item_model.h"

#include <QApplication>
#include <QDir>
#include <QFileInfo>
#include <QImage>
#include <QLabel>
#include <QListView>
#include <QMouseEvent>
#include <QTemporaryDir>
#include <QToolButton>

#include <iostream>

namespace {

bool height_preview_contract(const QString& ordinary_path, const QString& disguised_png, const QString& capture_dir) {
    const auto fail = [](const char* message) {
        std::cerr << "Data node height preview: " << message << '\n';
        return false;
    };
    const QDir fixtures(QString::fromUtf8(STUDIO_HEIGHT_TESTDATA_DIR));
    const QStringList height_paths{
        fixtures.filePath("synthetic_laser_single_channel_height.tif"),
        fixtures.filePath("mvtec_cable_gland_xyz_height.tiff")};
    QStringList paths = height_paths;
    paths << ordinary_path << disguised_png;
    const studio::DatasetImportResult imported = studio::DatasetImportService::import_paths({}, paths, false);
    const QStringList valid = studio::DatasetImportService::valid_paths(imported.config);
    if (!imported.error.isEmpty() || imported.added != 4 || valid.size() != 3) {
        return fail("unexpected import result");
    }

    for (const QString& height_path : height_paths) {
        studio::DatasetImportDialog dialog(imported.config);
        dialog.show();
        const auto capture = [&](const QString& mode) {
            return capture_dir.isEmpty() || dialog.grab().save(QDir(capture_dir).filePath(
                QFileInfo(height_path).completeBaseName() + "-" + mode + ".png"));
        };
        QListView* list = dialog.findChild<QListView*>("datasetImportImageList");
        QLabel* preview = dialog.findChild<QLabel*>("datasetImportPreview");
        QToolButton* pseudocolor = dialog.findChild<QToolButton*>("datasetHeightPseudocolor");
        QWidget* slider = dialog.findChild<QWidget*>("datasetHeightColorRange");
        if (!list || !preview || !pseudocolor || !slider || pseudocolor->icon().pixmap(20, 20).isNull() ||
            pseudocolor->toolTip().isEmpty()) {
            return fail("preview controls, icon or tooltip missing");
        }

        QModelIndex height_index;
        QModelIndex ordinary_index;
        for (int row = 0; row < list->model()->rowCount(); ++row) {
            const QModelIndex index = list->model()->index(row, 0);
            const QString path = QDir::fromNativeSeparators(index.data(studio::DatasetItemModel::PathRole).toString());
            if (path == QDir::fromNativeSeparators(height_path)) {
                height_index = index;
            }
            if (path == QDir::fromNativeSeparators(ordinary_path)) {
                ordinary_index = index;
            }
        }
        if (!height_index.isValid() || !height_index.data(studio::DatasetItemModel::ValidRole).toBool() ||
            !ordinary_index.isValid()) {
            return fail("height or ordinary file not found in the inventory");
        }

        list->setCurrentIndex(height_index);
        QApplication::processEvents();
        if (list->viewport()->width() < list->gridSize().width()) {
            return fail("the selected file path squeezed the sample list");
        }
        const QImage grayscale = preview->pixmap(Qt::ReturnByValue).toImage();
        if (grayscale.isNull() || !grayscale.isGrayscale() || !pseudocolor->isVisible() ||
            pseudocolor->isChecked() || slider->isVisible()) {
            return fail("default grayscale state differs");
        }
        if (!capture("grayscale")) {
            return fail("could not capture the grayscale dialog");
        }

        pseudocolor->click();
        QApplication::processEvents();
        const QImage full_color = preview->pixmap(Qt::ReturnByValue).toImage();
        if (full_color.isNull() || full_color.isGrayscale() || !slider->isVisible()) {
            return fail("pseudocolor toggle or range slider did not activate");
        }

        const int y = slider->height() / 2;
        const auto drag = [slider, y](int start, int end) {
            QMouseEvent press(QEvent::MouseButtonPress, QPointF(start, y), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
            QMouseEvent move(QEvent::MouseMove, QPointF(end, y), Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
            QMouseEvent release(QEvent::MouseButtonRelease, QPointF(end, y), Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
            QApplication::sendEvent(slider, &press);
            QApplication::sendEvent(slider, &move);
            QApplication::sendEvent(slider, &release);
        };
        drag(9, slider->width() / 4);
        const QImage lower_changed = preview->pixmap(Qt::ReturnByValue).toImage();
        drag(slider->width() - 10, 3 * slider->width() / 4);
        const QImage narrowed = preview->pixmap(Qt::ReturnByValue).toImage();
        if (narrowed.size() != full_color.size() || lower_changed == full_color || narrowed == lower_changed) {
            return fail("range handles did not recolor the full preview");
        }
        if (!capture("pseudocolor")) {
            return fail("could not capture the pseudocolor dialog");
        }

        pseudocolor->click();
        QApplication::processEvents();
        const QImage grayscale_again = preview->pixmap(Qt::ReturnByValue).toImage();
        if (slider->isVisible() || grayscale_again.isNull() || !grayscale_again.isGrayscale()) {
            return fail("toggling off did not restore grayscale");
        }

        list->setCurrentIndex(ordinary_index);
        QApplication::processEvents();
        const QImage ordinary = preview->pixmap(Qt::ReturnByValue).toImage();
        if (ordinary.isNull() || ordinary.isGrayscale() || pseudocolor->isVisible() || slider->isVisible()) {
            return fail("ordinary image preview differs");
        }
    }
    return true;
}

} // namespace

int main(int argc, char** argv) {
    QApplication application(argc, argv);
    studio::apply_ui_theme(application);
    const QStringList args = application.arguments();
    const QString capture_dir = args.size() == 3 && args.at(1) == "--capture" ? args.at(2) : QString{};
    QTemporaryDir files;
    if (!files.isValid()) {
        return 1;
    }

    QImage ordinary(80, 60, QImage::Format_RGB888);
    ordinary.fill(QColor("#C65B32"));
    const QString ordinary_path = files.filePath("ordinary.png");
    const QString disguised_png = files.filePath("png_named_as_height.tiff");
    if (!ordinary.save(ordinary_path) || !ordinary.save(disguised_png, "PNG")) {
        return 2;
    }
    return height_preview_contract(ordinary_path, disguised_png, capture_dir) ? 0 : 3;
}
