#pragma once

#include "modules/workflow/model/workflow.h"

#include <QDialog>

class QLabel;
class QListView;
class QDragEnterEvent;
class QDropEvent;
class QModelIndex;
class QToolButton;

namespace studio {

class ImagePreview;

class DatasetItemModel;
class HeightColorRangeSlider;

class DatasetImportDialog final : public QDialog {
public:
    explicit DatasetImportDialog(const DatasetConfig& current, QWidget* parent = nullptr);
    const DatasetConfig& result() const { return working_; }

protected:
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dropEvent(QDropEvent* event) override;

private:
    void choose_folder();
    void choose_files();
    void import_paths(const QStringList& paths, bool append);
    void refresh();
    void show_preview(const QModelIndex& index);
    void clear_preview();
    void update_height_preview();

    DatasetConfig working_;
    DatasetItemModel* model_ = nullptr;
    QListView* images_ = nullptr;
    QLabel* summary_ = nullptr;
    QLabel* preview_ = nullptr;
    QLabel* detail_ = nullptr;
    QToolButton* pseudocolor_ = nullptr;
    HeightColorRangeSlider* color_range_ = nullptr;
    ImagePreview* display_ = nullptr;
    QList<QWidget*> import_controls_;
    bool importing_ = false;
};

} // namespace studio
