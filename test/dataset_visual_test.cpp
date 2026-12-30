#include "modules/task/application/annotation/roi_batch_apply.h"
#include "modules/task/ui/image/image_viewport_transform.h"
#include "modules/workflow/model/workflow.h"

#include <QApplication>
#include <QImage>
#include <QPainter>
#include <QTemporaryDir>
#include <cstdio>

static bool roi_failure(int line) {
    fprintf(stderr, "Annotation tool check failed at line %d\n", line);
    return false;
}

static bool check_roi_forward(const QTemporaryDir& directory) {
    const QString source = directory.filePath("pattern.png");
    const QString target = directory.filePath("translated.png");
    QImage pattern(32, 24, QImage::Format_RGB32);
    pattern.fill(Qt::white);
    QPainter painter(&pattern);
    painter.fillRect(4, 4, 12, 16, Qt::black);
    painter.fillRect(20, 8, 8, 4, Qt::red);
    painter.end();
    const QRect expected(37, 17, 48, 12);
    QImage image(110, 80, QImage::Format_RGB32);
    image.fill(Qt::black);
    QPainter output(&image);
    output.drawImage(expected, pattern);
    output.end();
    if (!pattern.save(source) || !image.save(target)) { return roi_failure(__LINE__); }

    studio::TaskDatasetBinding data;
    const QRect previous(1, 2, 3, 4);
    for (const char* id : {"after", "hidden", "current", "before"}) {
        studio::TaskSampleBinding sample;
        sample.sample_id = id;
        sample.image_paths = {(sample.sample_id == "current" ? source : target).toStdString()};
        sample.image_rois = {previous};
        data.samples.push_back(sample);
    }
    studio::RoiBatchRequest request{"current", 0, pattern.rect(), pattern.rect(),
        studio::RoiApplyScope::Forward, true, {"before", "current", "after"}};
    if (studio::apply_roi_batch(data, request) != 0 ||
        data.samples[0].image_roi(0) != expected || data.samples[1].image_roi(0) != previous ||
        data.samples[2].image_roi(0) != pattern.rect() || data.samples[3].image_roi(0) != previous) {
        return roi_failure(__LINE__);
    }
    request.auto_match = false;
    if (studio::apply_roi_batch(data, request) != 0 ||
        data.samples[0].image_roi(0) != pattern.rect() || data.samples[3].image_roi(0) != previous) {
        return roi_failure(__LINE__);
    }
    const QString unrelated = directory.filePath("unrelated.png");
    image.fill(Qt::black);
    if (!image.save(unrelated)) { return roi_failure(__LINE__); }
    data.samples[3].image_paths = {unrelated.toStdString()};
    data.samples[2].image_rois = {previous};
    request.scope = studio::RoiApplyScope::Specific;
    request.auto_match = true;
    if (studio::apply_roi_batch(data, request) != 0 ||
        data.samples[0].image_roi(0) != expected || data.samples[3].image_roi(0) != previous ||
        data.samples[1].image_roi(0) != previous || data.samples[2].image_roi(0) != pattern.rect()) {
        return roi_failure(__LINE__);
    }
    // A new reference replaces the previous match when the target still matches.
    const QRect second(32, 10, 60, 28);
    request = {"hidden", 0, second, second, studio::RoiApplyScope::Specific, true,
               {"hidden", "after"}};
    if (studio::apply_roi_batch(data, request) != 0 ||
        data.samples[0].image_roi(0) != second || data.samples[3].image_roi(0) != previous) {
        return roi_failure(__LINE__);
    }
    return true;
}

int check_height_preview(QApplication& application);

int main(int argc, char** argv) {
    QApplication application(argc, argv);
    if (application.arguments().contains("--height")) {
        return check_height_preview(application);
    }
    // Zoom and pan must preserve the image pixel under the translated anchor.
    studio::ImageViewportTransform viewport;
    const QSize source(100, 50);
    const QSize area(200, 200);
    if (viewport.map_to_image({100, 20}, source, area) != QPoint(-1, -1) ||
        !viewport.zoom_at({100, 100}, 2.0, source, area)) {
        return 142;
    }
    viewport.pan_by({10, -20});
    if (viewport.map_to_image({110, 80}, source, area) != QPoint(50, 25)) {
        return 143;
    }
    QTemporaryDir directory;
    return directory.isValid() && check_roi_forward(directory) ? 0 : 1;
}
