#include "annular_samples.h"
#include "modules/workflow/model/workflow.h"
#include "modules/settings/application/annotation_preferences.h"

#include <common/meta/ai_meta_data.h>
#include <common/processor/annular_map.h>
#include <common/processor/processor.h>
#include <inference/inference_service.h>

#include <QCryptographicHash>
#include <QDataStream>
#include <QDir>
#include <QFileInfo>
#include <QSaveFile>
#include <QStandardPaths>
#include <memory>
#include <stdexcept>

namespace studio {
namespace {
using jocelin::geo::AnnularTransform;
using jocelin::geo::Annulus;
using jocelin::processor::AnnularMap;
namespace processor = jocelin::processor;

QString strip_path(const cv::Mat& source, Annulus ring, QString directory) {
    if (directory.isEmpty()) {
        const QString root = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
        if (root.isEmpty()) { throw std::runtime_error("Application cache directory unavailable"); }
        directory = QDir(root).filePath("annular-v1");
    }
    if (!QDir().mkpath(directory)) { throw std::runtime_error("Cannot create annular cache directory"); }
    QByteArray geometry;
    QDataStream stream(&geometry, QIODevice::WriteOnly);
    stream << source.cols << source.rows << ring.cx << ring.cy << ring.inner_radius << ring.outer_radius;
    QCryptographicHash hash(QCryptographicHash::Sha256);
    hash.addData(geometry);
    for (int y = 0; y < source.rows; ++y) {
        hash.addData(source.ptr<char>(y), source.cols * 3);
    }
    return QDir(directory).filePath(QString::fromLatin1(hash.result().toHex()) + ".png");
}

void save_strip(const QString& path, const cv::Mat& strip) {
    std::vector<uchar> bytes;
    QSaveFile file(path);
    if (!cv::imencode(".png", strip, bytes) || !file.open(QIODevice::WriteOnly) ||
        file.write(reinterpret_cast<const char*>(bytes.data()), static_cast<qint64>(bytes.size())) !=
            static_cast<qint64>(bytes.size()) || !file.commit()) {
        throw std::runtime_error("Cannot save unwrapped image: " + path.toStdString());
    }
}

} // namespace

struct AnnularMaps {
    Annulus ring{};
    cv::Size size;
    std::unique_ptr<AnnularMap> forward;
    std::unique_ptr<AnnularMap> inverse;

    const AnnularMap& get(const AnnularTransform& transform, cv::Size source, AnnularMap::Direction direction) {
        const Annulus next = transform.ring();
        if (size != source || ring.cx != next.cx || ring.cy != next.cy ||
            ring.inner_radius != next.inner_radius || ring.outer_radius != next.outer_radius) {
            forward.reset();
            inverse.reset();
            ring = next;
            size = source;
        }
        auto& map = direction == AnnularMap::Direction::Unwrap ? forward : inverse;
        if (!map) { map = std::make_unique<AnnularMap>(transform, source, direction); }
        return *map;
    }
};

TrainingRings training_rings(const TaskNodeConfig& task) {
    TrainingRings rings;
    if (task.task == "sg") {
        for (const TaskSampleBinding& sample : task.dataset_binding.samples) {
            const jocelin::geo::Annulus ring = sample.image_annulus(0);
            if (sample.selected && ring.valid()) {
                rings.emplace(sample.sample_id, ring);
            }
        }
    }
    return rings;
}

AnnularCache make_annular_cache() {
    return std::make_shared<AnnularMaps>();
}

namespace {
// Build the forward map lazily. A cache hit without supervision needs no forward sampling.
class Strip {
public:
    Strip(const cv::Mat& source, Annulus ring, AnnularMaps& cache, bool save, const QString& directory = {})
        : transform(ring), size(source.size()), maps(cache) {
        if (!ring.fits(size.width, size.height)) { throw std::runtime_error("Annular ROI outside image"); }
        if (save) {
            path = strip_path(source, ring, directory);
            if (QFileInfo::exists(path)) {
                image = processor::read_image_file(path.toStdString(), cv::IMREAD_COLOR);
                if (image.size() == cv::Size(transform.width(), transform.height())) { return; }
            }
        }
        image = map().image(source);
        if (save) { save_strip(path, image); }
    }

    const AnnularMap& map() {
        return maps.get(transform, size, AnnularMap::Direction::Unwrap);
    }

    AnnularTransform transform;
    cv::Size size;
    QString path;
    cv::Mat image;
private:
    AnnularMaps& maps;
};

} // namespace

void prepare_annular_sample(jocelin::meta::AiMetaData& sample, Annulus ring,
                            const QString& temporary_directory, int classes, const AnnularCache& cache) {
    if (sample.image_paths.empty() || !sample.roi.empty()) {
        throw std::runtime_error("Invalid SG geometry for " + sample.sample_id);
    }
    const cv::Mat source = processor::read_image_file(sample.image_paths.front(), cv::IMREAD_COLOR);
    if (source.empty()) { throw std::runtime_error("Cannot read " + sample.image_paths.front()); }
    Strip strip(source, ring, *cache, true, temporary_directory);
    if (!sample.regions.empty()) {
        const auto labels = processor::regions_to_label_tensor(sample.regions, source.rows, source.cols);
        const auto ignored = labels.eq(-100);
        if (((labels.lt(0) | labels.ge(classes) | labels.gt(255)) & ignored.logical_not()).any().item<bool>()) {
            throw std::runtime_error("Invalid SG class for " + sample.sample_id);
        }
        const auto bytes = labels.masked_fill(ignored, 0).to(torch::kUInt8);
        const cv::Mat pixels(source.size(), CV_8U, bytes.data_ptr<unsigned char>());
        sample.regions = processor::mask_mat_to_regions(strip.map().mask(pixels));
        if (ignored.any().item<bool>()) {
            const cv::Mat mask(source.size(), CV_8U, ignored.data_ptr<bool>());
            auto regions = processor::mask_mat_to_regions(strip.map().mask(mask));
            for (auto& region : regions) {
                for (auto& run : region.vRun) { run.label = -100; }
                sample.regions.push_back(std::move(region));
            }
        }
    }
    if (!sample.mask.empty()) {
        const auto excluded = processor::regions_to_exclusion_mask(sample.mask, source.rows, source.cols);
        const cv::Mat pixels(source.size(), CV_8U, excluded.data_ptr<bool>());
        sample.mask = processor::mask_mat_to_regions(strip.map().mask(pixels));
    }
    sample.image_paths.front() = strip.path.toStdString();
}

void set_annular_mapping(jocelin::inference::InferenceTarget& target, Annulus ring, const AnnularCache& cache) {
    target.outside_domain = [ring, cache](cv::Size size) {
        const AnnularTransform transform(ring);
        return cache->get(transform, size, AnnularMap::Direction::Restore).outside_mask();
    };
    target.map_segmentation = [ring, cache, save = annular_cache_enabled()](const cv::Mat& source,
                                                                    const cv::Mat& exclusion) {
        Strip strip(source, ring, *cache, save);
        if (!exclusion.empty()) { strip.image.setTo(0, strip.map().mask(exclusion)); }
        const AnnularMap inverse = cache->get(strip.transform, source.size(), AnnularMap::Direction::Restore);
        jocelin::inference::SegmentationMapping mapping;
        mapping.input = strip.image;
        mapping.outside = inverse.outside_mask();
        mapping.restore = [inverse, size = strip.image.size()](const cv::Mat& plane, bool discrete) {
            cv::Mat aligned = plane;
            if (plane.size() != size) {
                cv::resize(plane, aligned, size, 0, 0, discrete ? cv::INTER_NEAREST : cv::INTER_LINEAR);
            }
            return discrete ? inverse.mask(aligned) : inverse.image(aligned);
        };
        return mapping;
    };
}
} // namespace studio
