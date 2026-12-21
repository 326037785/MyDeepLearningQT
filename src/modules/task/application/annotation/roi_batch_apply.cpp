#include "roi_batch_apply.h"
#include "common/image/template_match.h"
#include "modules/task/application/task_dataset_binding.h"

#include <QImageReader>
#include <algorithm>
#include <unordered_map>

namespace studio {
namespace {
QImage read_image(const std::string& path) {
    QImageReader reader(QString::fromStdString(path));
    reader.setAutoTransform(true);
    return reader.read();
}

void store_roi(TaskSampleBinding& sample, size_t index, QRect roi) {
    sample.image_rois.resize(sample.image_paths.size());
    sample.image_rois[index] = roi;
    sample.image_annuli.resize(sample.image_paths.size());
    sample.image_annuli[index] = {};
}

void store_annulus(TaskSampleBinding& sample, size_t index, jocelin::geo::Annulus annulus) {
    sample.image_annuli.resize(sample.image_paths.size());
    sample.image_annuli[index] = annulus;
    sample.image_rois.resize(sample.image_paths.size());
    sample.image_rois[index] = {};
}
}

int apply_roi_batch(TaskDatasetBinding& data, const RoiBatchRequest& request) {
    const bool specific = request.scope == RoiApplyScope::Specific;
    if (specific && !request.auto_match) { return 0; }
    const auto current = std::find(request.ids.begin(), request.ids.end(), request.source_id);
    std::unordered_map<std::string, TaskSampleBinding*> samples;
    for (TaskSampleBinding& sample : data.samples) { samples.emplace(sample.sample_id, &sample); }
    TaskSampleBinding* source = samples[request.source_id];
    const size_t index = request.image_index;
    if (!source || current == request.ids.end() || index >= source->image_paths.size()) { return -1; }

    if (request.shape == RoiShape::Annulus) {
        if (request.auto_match || !request.annulus.valid()) { return -1; }
        store_annulus(*source, index, request.annulus);
        int skipped = 0;
        const auto first = request.scope == RoiApplyScope::Forward ? current + 1 : request.ids.begin();
        for (auto it = first; it != request.ids.end(); ++it) {
            TaskSampleBinding* sample = samples[*it];
            if (!sample) { continue; }
            for (size_t i = 0; i < sample->image_paths.size(); ++i) {
                if (sample == source && i == index) { continue; }
                const QSize size = roi_image_size(sample->image_paths[i]);
                if (size.isEmpty() || !request.annulus.fits(size.width(), size.height())) {
                    ++skipped;
                    continue;
                }
                store_annulus(*sample, i, request.annulus);
            }
        }
        return skipped;
    }

    if (!request.effective.isValid()) { return -1; }

    QImage pattern;
    if (request.auto_match) {
        pattern = read_image(source->image_paths[index]).copy(request.effective);
        if (pattern.isNull()) { return -1; }
    }
    TemplateMatcher matcher(pattern);
    store_roi(*source, index, request.effective);
    const bool limit_error = request.scope != RoiApplyScope::All;
    int skipped = 0;
    const auto first = request.scope == RoiApplyScope::Forward ? current + 1 : request.ids.begin();
    for (auto it = first; it != request.ids.end(); ++it) {
        TaskSampleBinding* sample = samples[*it];
        if (!sample) { continue; }
        for (size_t i = 0; i < sample->image_paths.size(); ++i) {
            if (sample == source && i == index) { continue; }
            const std::string& path = sample->image_paths[i];
            QRect roi;
            if (request.auto_match) {
                const TemplateMatch match = matcher.match(read_image(path));
                if (!match.rect.isValid()) { ++skipped; continue; }
                if (limit_error && match.normalized_error > request.max_error) { continue; }
                roi = match.rect;
            } else {
                const QSize size = roi_image_size(path);
                if (size.isEmpty()) { ++skipped; continue; }
                roi = request.draft.intersected(QRect(QPoint(), size));
            }
            store_roi(*sample, i, roi);
        }
    }
    return skipped;
}
} // namespace studio
