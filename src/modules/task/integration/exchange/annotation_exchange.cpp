#include "modules/task/integration/exchange/annotation_exchange.h"
#include "modules/task/application/annotation/segmentation_annotation_state.h"
#include "modules/task/integration/exchange/annotation_codec.h"

#include "modules/task/application/task_dataset_binding.h"

#include <QDir>
#include <QBuffer>
#include <QImageReader>
#include <QPainter>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QUuid>

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <set>
#include <stdexcept>

namespace studio {
namespace {

constexpr auto NativeManifest = "dataset.dlmeta.json";

[[noreturn]] void invalid_annotation(
    const QString& context,
    const QString& detail)
{
    throw std::runtime_error(
        (context + ": " + detail).toStdString());
}

void require_exact_fields(
    const QJsonObject& object,
    std::initializer_list<const char*> fields,
    const QString& context)
{
    std::set<QString> expected;
    for (const char* field : fields) {
        const QString name = QString::fromLatin1(field);
        expected.insert(name);
        if (!object.contains(name))
            invalid_annotation(
                context, "missing field '" + name + "'");
    }
    for (auto iterator = object.begin();
         iterator != object.end(); ++iterator) {
        if (expected.count(iterator.key()) == 0)
            invalid_annotation(
                context,
                "unexpected field '" + iterator.key() + "'");
    }
}

QString required_string(
    const QJsonObject& object,
    const char* field,
    const QString& context)
{
    const auto value = object.value(QString::fromLatin1(field));
    if (!value.isString())
        invalid_annotation(
            context,
            "field '" + QString::fromLatin1(field) +
                "' must be a string");
    return value.toString();
}

bool required_bool(
    const QJsonObject& object,
    const char* field,
    const QString& context)
{
    const auto value = object.value(QString::fromLatin1(field));
    if (!value.isBool())
        invalid_annotation(
            context,
            "field '" + QString::fromLatin1(field) +
                "' must be a boolean");
    return value.toBool();
}

int required_integer(
    const QJsonObject& object,
    const char* field,
    const QString& context)
{
    const auto value = object.value(QString::fromLatin1(field));
    const double number = value.toDouble();
    if (!value.isDouble() || !std::isfinite(number) ||
        std::trunc(number) != number ||
        number < std::numeric_limits<int>::min() ||
        number > std::numeric_limits<int>::max())
        invalid_annotation(
            context,
            "field '" + QString::fromLatin1(field) +
                "' must be an integer");
    return static_cast<int>(number);
}

QJsonArray required_array(
    const QJsonObject& object,
    const char* field,
    const QString& context)
{
    const auto value = object.value(QString::fromLatin1(field));
    if (!value.isArray())
        invalid_annotation(
            context,
            "field '" + QString::fromLatin1(field) +
                "' must be an array");
    return value.toArray();
}

QJsonObject required_object(
    const QJsonObject& object,
    const char* field,
    const QString& context)
{
    const auto value = object.value(QString::fromLatin1(field));
    if (!value.isObject())
        invalid_annotation(
            context,
            "field '" + QString::fromLatin1(field) +
                "' must be an object");
    return value.toObject();
}

QJsonObject read_object(const QString& path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        throw std::runtime_error(
            ("cannot open annotation metadata: " + path).toStdString());
    QJsonParseError error;
    const auto document = QJsonDocument::fromJson(file.readAll(), &error);
    if (error.error != QJsonParseError::NoError || !document.isObject())
        throw std::runtime_error(
            ("invalid annotation JSON: " + error.errorString()).toStdString());
    return document.object();
}

void write_object(const QString& path, const QJsonObject& object) {
    QSaveFile file(path);
    const QByteArray bytes =
        QJsonDocument(object).toJson(QJsonDocument::Indented);
    if (!file.open(QIODevice::WriteOnly) ||
        file.write(bytes) != bytes.size() || !file.commit())
        throw std::runtime_error(
            ("cannot write annotation metadata: " + path).toStdString());
}

QString locate_manifest(const QString& source) {
    const QFileInfo info(source);
    if (info.isFile()) return info.absoluteFilePath();
    if (!info.isDir())
        throw std::runtime_error("annotation import source does not exist");
    const QDir directory(info.absoluteFilePath());
    const QString native = directory.filePath(NativeManifest);
    if (QFileInfo(native).isFile()) return native;
    const QString ilabelled = directory.filePath("label_map.json");
    if (QFileInfo(ilabelled).isFile()) return ilabelled;

    QStringList candidates;
    QDirIterator iterator(
        directory.absolutePath(), {NativeManifest, "label_map.json"},
        QDir::Files, QDirIterator::Subdirectories);
    while (iterator.hasNext()) candidates.push_back(iterator.next());
    if (candidates.size() == 1) return candidates.front();
    if (candidates.empty())
        throw std::runtime_error(
            "no supported annotation manifest was detected");
    throw std::runtime_error(
        "multiple annotation datasets were detected; select one export folder directly");
}

QString unique_destination(
    const QDir& directory,
    const QString& file_name,
    std::set<QString>& used)
{
    const QFileInfo input(file_name);
    const QString stem = input.completeBaseName();
    const QString suffix =
        input.suffix().isEmpty() ? QString{} : "." + input.suffix();
    QString candidate = input.fileName();
    int index = 2;
    while (used.count(candidate.toLower()) != 0 ||
           QFileInfo(directory.filePath(candidate)).exists())
        candidate = stem + "-" + QString::number(index++) + suffix;
    used.insert(candidate.toLower());
    return candidate;
}

void copy_file(const QString& source, const QString& destination) {
    if (!QFileInfo(source).isFile())
        throw std::runtime_error(
            ("annotation resource does not exist: " + source).toStdString());
    if (QFileInfo(destination).exists() && !QFile::remove(destination))
        throw std::runtime_error(
            ("cannot replace annotation resource: " + destination).toStdString());
    if (!QFile::copy(source, destination))
        throw std::runtime_error(
            ("cannot copy annotation resource to: " + destination).toStdString());
}

QJsonArray strings_to_json(const std::vector<std::string>& values) {
    QJsonArray array;
    for (const auto& value : values)
        array.append(QString::fromStdString(value));
    return array;
}

std::vector<std::string> strings_from_json(
    const QJsonValue& value,
    const QDir& base)
{
    if (!value.isArray())
        throw std::runtime_error("annotation image_paths must be an array");
    std::vector<std::string> values;
    for (const auto& entry : value.toArray()) {
        if (!entry.isString() || entry.toString().isEmpty())
            throw std::runtime_error(
                "annotation image_paths contains an invalid path");
        values.push_back(
            QFileInfo(base.absoluteFilePath(entry.toString()))
                .absoluteFilePath().toStdString());
    }
    return values;
}

AnnotationClass class_from_json(const QJsonObject& value) {
    const QString context = "Annotation class";
    require_exact_fields(
        value,
        {"id", "name", "color",
         "visible", "locked"},
        context);
    AnnotationClass result{
        required_string(
            value, "id", context).toStdString(),
        required_string(
            value, "name", context).toStdString(),
        required_string(
            value, "color", context).toStdString(),
        required_bool(
            value, "visible", context),
        required_bool(
            value, "locked", context)};
    if (result.id.empty() || result.name.empty() ||
        result.color.empty())
        throw std::runtime_error("annotation class is incomplete");
    return result;
}

AnnotationImportResult import_native(const QString& manifest) {
    const QJsonObject root = read_object(manifest);
    const QString context = "Annotation bundle";
    const bool has_split_settings =
        root.contains("split_settings");
    if (has_split_settings)
        require_exact_fields(
            root,
            {"format", "task", "preprocessing",
             "split_settings", "classes", "samples"},
            context);
    else
        require_exact_fields(
            root,
            {"format", "task", "preprocessing",
             "classes", "samples"},
            context);
    if (required_string(root, "format", context) !=
            "deep_learning_annotation_bundle" ||
        required_string(root, "task", context) != "sg")
        throw std::runtime_error(
            "unsupported DeepLearning annotation bundle");

    AnnotationImportResult result;
    result.format_id = QStringLiteral("studio-native");
    result.source = manifest;
    const QDir base(QFileInfo(manifest).absolutePath());
    result.dataset.directory = base.absolutePath().toStdString();

    std::set<std::string> class_ids;
    for (const auto& entry :
         required_array(root, "classes", context)) {
        if (!entry.isObject())
            throw std::runtime_error("annotation class must be an object");
        auto value = class_from_json(entry.toObject());
        if (!class_ids.insert(value.id).second)
            throw std::runtime_error(
                "annotation class ids must be unique");
        result.binding.classes.push_back(std::move(value));
    }
    if (result.binding.classes.empty() || result.binding.classes.size() > 256 ||
        result.binding.classes.front().id != "background" || !result.binding.classes.front().locked) {
        throw std::runtime_error("SG Class List requires a locked background at index 0 and at most 256 entries");
    }

    const auto preprocessing =
        required_object(root, "preprocessing", context);
    require_exact_fields(
        preprocessing, {"normalize", "bgr_to_rgb"},
        "Annotation preprocessing");
    result.binding.preprocessing.normalize =
        required_bool(
            preprocessing, "normalize",
            "Annotation preprocessing");
    result.binding.preprocessing.bgr_to_rgb =
        required_bool(
            preprocessing, "bgr_to_rgb",
            "Annotation preprocessing");
    if (has_split_settings) {
        const auto split = required_object(
            root, "split_settings", context);
        require_exact_fields(
            split,
            {"strategy", "train_percent", "validation_percent",
             "test_percent", "seed"},
            "Annotation split settings");
        result.binding.split_settings.strategy =
            required_string(
                split, "strategy",
                "Annotation split settings").toStdString();
        result.binding.split_settings.train_percent =
            required_integer(
                split, "train_percent",
                "Annotation split settings");
        result.binding.split_settings.validation_percent =
            required_integer(
                split, "validation_percent",
                "Annotation split settings");
        result.binding.split_settings.test_percent =
            required_integer(
                split, "test_percent",
                "Annotation split settings");
        const int seed = required_integer(
            split, "seed", "Annotation split settings");
        if (result.binding.split_settings.strategy != "stratified" ||
            result.binding.split_settings.train_percent < 0 ||
            result.binding.split_settings.validation_percent < 0 ||
            result.binding.split_settings.test_percent < 0 ||
            result.binding.split_settings.train_percent +
                    result.binding.split_settings.validation_percent +
                    result.binding.split_settings.test_percent != 100 ||
            seed < 0)
            throw std::runtime_error(
                "annotation split settings are invalid");
        result.binding.split_settings.seed =
            static_cast<std::uint32_t>(seed);
    }

    int bucket_capacity = 0;
    std::set<std::string> sample_ids;
    for (const auto& entry :
         required_array(root, "samples", context)) {
        if (!entry.isObject())
            throw std::runtime_error("annotation sample must be an object");
        const auto value = entry.toObject();
        const bool has_split_manual =
            value.contains("split_manual");
        if (has_split_manual)
            require_exact_fields(
                value,
                {"sample_id", "image_paths", "selected",
                 "mask_path", "split",
                 "split_manual", "annotation_state",
                 "quality_issues"},
                "Annotation sample");
        else
            require_exact_fields(
                value,
                {"sample_id", "image_paths", "selected",
                 "mask_path", "split",
                 "annotation_state", "quality_issues"},
                "Annotation sample");
        TaskSampleBinding sample;
        sample.sample_id =
            required_string(
                value, "sample_id",
                "Annotation sample").toStdString();
        sample.image_paths =
            strings_from_json(value.value("image_paths"), base);
        sample.selected =
            required_bool(
                value, "selected", "Annotation sample");
        const QString mask =
            required_string(
                value, "mask_path", "Annotation sample");
        sample.split =
            normalized_split(
                required_string(
                    value, "split",
                    "Annotation sample").toStdString());
        sample.split_manual = has_split_manual
            ? required_bool(
                  value, "split_manual",
                  "Annotation sample")
            : sample.split != "unassigned";
        sample.annotation_state =
            required_string(
                value, "annotation_state",
                "Annotation sample").toStdString();
        if (sample.annotation_state != "unannotated" &&
            sample.annotation_state != "annotated")
            throw std::runtime_error(
                "annotation sample state is invalid");
        for (const auto& issue :
             required_array(
                 value, "quality_issues",
                 "Annotation sample")) {
            if (!issue.isString() ||
                issue.toString().isEmpty())
                throw std::runtime_error(
                    "annotation quality issue must be a non-empty string");
            sample.quality_issues.push_back(
                issue.toString().toStdString());
        }

        if (sample.sample_id.empty() || sample.image_paths.empty() ||
            !sample_ids.insert(sample.sample_id).second)
            throw std::runtime_error(
                "annotation sample identity is invalid or duplicated");
        bucket_capacity = std::max(
            bucket_capacity,
            static_cast<int>(sample.image_paths.size()));
        for (const auto& image_path : sample.image_paths) {
            DatasetConfig::Item item;
            item.path = image_path;
            item.sample_id = sample.sample_id;
            item.valid =
                QFileInfo(QString::fromStdString(image_path)).isFile();
            if (!item.valid)
                item.error =
                    "image referenced by annotation bundle does not exist";
            result.dataset.items.push_back(std::move(item));
        }
        if (!mask.isEmpty()) {
            const auto requested_state = sample.annotation_state;
            const QString resource = base.absoluteFilePath(mask);
            import_segmentation_annotation(result.binding.classes, sample, resource);
            if (requested_state == "unannotated") sample.annotation_state = "unannotated";
            if (!QFileInfo(resource).isFile())
                result.warnings.push_back("Missing mask for sample " + QString::fromStdString(sample.sample_id));
        }
        result.binding.samples.push_back(std::move(sample));
    }
    if (result.binding.samples.empty())
        throw std::runtime_error(
            "annotation bundle contains no samples");
    result.dataset.bucket_capacity = std::max(1, bucket_capacity);
    return result;
}

AnnotationImportResult import_ilabelled(const QString& label_map_path) {
    const QJsonObject labels = read_object(label_map_path);
    AnnotationImportResult result;
    result.format_id = QStringLiteral("ilabelled-segmentation");
    result.source = label_map_path;
    const QDir root(QFileInfo(label_map_path).absolutePath());
    const QDir images(root.filePath("images"));
    const QDir masks(root.filePath("masks"));
    if (!images.exists() || !masks.exists())
        throw std::runtime_error(
            "iLabelled segmentation export must contain images/ and masks/");

    std::map<int, QString> ordered_labels;
    for (auto iterator = labels.begin(); iterator != labels.end(); ++iterator) {
        bool ok = false;
        const int value = iterator.key().toInt(&ok);
        if (!ok || value < 0 || value > 255 ||
            !iterator.value().isString() ||
            iterator.value().toString().trimmed().isEmpty())
            throw std::runtime_error(
                "iLabelled label_map contains an invalid label");
        if (value > 0)
            ordered_labels[value] =
                iterator.value().toString().trimmed();
    }
    if (ordered_labels.empty())
        throw std::runtime_error(
            "iLabelled label_map contains no foreground classes");
    result.binding.classes.push_back({"background", "background", "#000000", true, true});
    std::vector<int> source_labels(256, -1);
    source_labels[0] = 0;
    for (const auto& [mask_value, name] : ordered_labels) {
        source_labels[mask_value] = static_cast<int>(result.binding.classes.size());
        result.binding.classes.push_back({
            "class-" + std::to_string(mask_value),
            name.toStdString(),
            default_class_color(mask_value),
            true,
            false});
    }

    result.dataset.directory = root.absolutePath().toStdString();
    for (const auto& image : images.entryInfoList(QDir::Files, QDir::Name)) {
        const std::vector<std::string> paths{
            image.absoluteFilePath().toStdString()};
        const std::string sample_id = stable_sample_id(paths);
        result.dataset.items.push_back({
            paths.front(), {}, true, sample_id});

        TaskSampleBinding sample;
        sample.sample_id = sample_id;
        sample.image_paths = paths;
        sample.split = "unassigned";
        const QString mask =
            masks.filePath(image.completeBaseName() + ".png");
        import_segmentation_annotation(result.binding.classes, sample,
            QFileInfo(mask).isFile() ? mask : QString{}, source_labels);
        result.binding.samples.push_back(std::move(sample));
    }
    if (result.dataset.items.empty())
        throw std::runtime_error(
            "iLabelled export contains no images");
    return result;
}

void paint_labelme_shape(const QJsonObject& shape, int label, QImage& target, const QString& context) {
    const QString type = required_string(shape, "shape_type", context);
    if (!shape.value("flags").toObject().isEmpty() ||
        !shape.value("description").toString().isEmpty() ||
        (type != "mask" && !shape.value("mask").toString().isEmpty())) {
        invalid_annotation(context, "Shape metadata or embedded mask cannot be preserved");
    }
    if (!shape.value("group_id").isNull() && shape.contains("group_id")) {
        invalid_annotation(context, "Instance groups cannot be preserved in segmentation");
    }
    QPolygonF points;
    for (const QJsonValue& point : required_array(shape, "points", context)) {
        const QJsonArray xy = point.toArray();
        if (xy.size() != 2) {
            invalid_annotation(context, "Expected an x/y pair");
        }
        const double x = xy.at(0).toDouble(-1);
        const double y = xy.at(1).toDouble(-1);
        if (x < 0 || y < 0 || x >= target.width() || y >= target.height()) {
            invalid_annotation(context, "Invalid or out-of-bounds point");
        }
        points.append(QPointF(x, y));
    }
    QImage mask;
    QPoint origin;
    if (type == "mask" && points.size() == 2) {
        origin = points.first().toPoint();
        const QRect rect(origin, points.last().toPoint());
        const QByteArray png = QByteArray::fromBase64(required_string(shape, "mask", context).toLatin1());
        mask = QImage::fromData(png, "PNG");
        if (mask.isNull() || mask.size() != rect.size() || !target.rect().contains(rect) ||
            points.first() != QPointF(origin) || points.last() != QPointF(rect.bottomRight())) {
            invalid_annotation(context, "Invalid LabelMe mask bounds or PNG");
        }
    } else if ((type == "polygon" && points.size() >= 3) ||
               (type == "rectangle" && points.size() == 2)) {
        mask = QImage(target.size(), QImage::Format_RGB32);
        mask.fill(Qt::black);
        QPainter painter(&mask);
        painter.setPen(Qt::white);
        painter.setBrush(Qt::white);
        if (type == "rectangle") {
            painter.drawRect(QRectF(points.first(), points.last()).normalized());
        } else {
            painter.drawPolygon(points);
        }
    } else {
        invalid_annotation(context, "Unsupported LabelMe shape or point count: " + type);
    }
    bool painted = false;
    for (int y = 0; y < mask.height(); ++y) {
        uchar* row = target.scanLine(y + origin.y()) + origin.x();
        for (int x = 0; x < mask.width(); ++x) {
            const QRgb pixel = mask.pixel(x, y);
            if (pixel == qRgb(0, 0, 0)) {
                continue;
            }
            if (pixel != qRgb(255, 255, 255) && pixel != qRgb(1, 1, 1)) {
                invalid_annotation(context, "Expected a binary mask");
            }
            if (row[x] && row[x] != label) {
                invalid_annotation(context, "Overlapping segmentation classes");
            }
            row[x] = static_cast<uchar>(label);
            painted = true;
        }
    }
    if (!painted) {
        invalid_annotation(context, "Empty LabelMe shape");
    }
}

QString export_labelme(const TaskDatasetBinding& binding, const QString& destination) {
    QDir root(destination);
    std::set<QString> stems;
    std::set<QString> names;
    for (size_t i = 1; i < binding.classes.size(); ++i) {
        const QString name = QString::fromStdString(binding.classes[i].name);
        if (name.trimmed().isEmpty() || name != name.trimmed() ||
            !names.insert(name.toCaseFolded()).second || name.compare("background", Qt::CaseInsensitive) == 0) {
            throw std::runtime_error("LabelMe requires distinct foreground names.");
        }
    }
    for (const TaskSampleBinding& sample : binding.samples) {
        if (sample.image_paths.size() != 1 || sample.annotation_state != "annotated") {
            throw std::runtime_error("LabelMe requires one image and a confirmed annotation per sample.");
        }
        const QFileInfo image(QString::fromStdString(sample.image_paths.front()));
        const QString stem = image.completeBaseName();
        if (!stems.insert(stem.toCaseFolded()).second || root.exists(image.fileName()) ||
            root.exists(stem + ".json") || !root.entryList({stem + ".*"}, QDir::Files).isEmpty()) {
            invalid_annotation(stem, "Duplicate LabelMe filename. Choose a different directory.");
        }
    }
    if (stems.empty() || !QDir().mkpath(root.absolutePath())) {
        throw std::runtime_error("No samples or invalid LabelMe directory.");
    }
    for (const TaskSampleBinding& sample : binding.samples) {
        const QFileInfo image(QString::fromStdString(sample.image_paths.front()));
        const QSize size = QImageReader(image.absoluteFilePath()).size();
        if (size.isEmpty()) {
            invalid_annotation(image.fileName(), "Unreadable image dimensions");
        }
        std::map<int, QRect> bounds;
        for (const auto& region : sample.regions) {
            for (const auto& run : region.vRun) {
                if (run.label <= 0 || run.label > 255 || size_t(run.label) >= binding.classes.size() ||
                    run.row < 0 || run.row >= size.height() || run.start < 0 ||
                    run.end <= run.start || run.end > size.width()) {
                    invalid_annotation(image.fileName(), "Invalid segmentation run or class");
                }
                bounds[run.label] |= QRect(run.start, run.row, run.end - run.start, 1);
            }
        }
        QJsonArray shapes;
        for (const auto& [label, rect] : bounds) {
            QImage mask(rect.size(), QImage::Format_Grayscale8);
            if (mask.isNull()) {
                throw std::runtime_error("Cannot allocate LabelMe mask.");
            }
            mask.fill(0);
            for (const auto& region : sample.regions) {
                for (const auto& run : region.vRun) {
                    if (run.label == label) {
                        std::fill_n(mask.scanLine(run.row - rect.top()) + (run.start - rect.left()),
                                    run.end - run.start, 255);
                    }
                }
            }
            QBuffer png;
            if (!png.open(QIODevice::WriteOnly) || !mask.save(&png, "PNG")) {
                throw std::runtime_error("Cannot encode LabelMe mask.");
            }
            shapes.append(QJsonObject{
                {"label", QString::fromStdString(binding.classes[label].name)},
                {"shape_type", "mask"}, {"flags", QJsonObject{}}, {"group_id", QJsonValue::Null},
                {"points", QJsonArray{QJsonArray{rect.left(), rect.top()}, QJsonArray{rect.right(), rect.bottom()}}},
                {"mask", QString::fromLatin1(png.data().toBase64())}});
        }
        const QByteArray bytes = QJsonDocument(QJsonObject{
            {"version", "5.5.0"}, {"flags", QJsonObject{}}, {"shapes", shapes},
            {"imagePath", image.fileName()}, {"imageData", QJsonValue::Null},
            {"imageWidth", size.width()}, {"imageHeight", size.height()}}).toJson();
        QFile json(root.filePath(image.completeBaseName() + ".json"));
        if (!QFile::copy(image.absoluteFilePath(), root.filePath(image.fileName())) ||
            !json.open(QIODevice::WriteOnly | QIODevice::NewOnly) ||
            json.write(bytes) != bytes.size() || !json.flush()) {
            invalid_annotation(image.fileName(), "Cannot write LabelMe pair. Check for incomplete files.");
        }
    }
    return root.absolutePath();
}

QString export_bundle(
    const TaskDatasetBinding& binding,
    const QString& destination,
    bool ilabelled)
{
    if (binding.classes.empty())
        throw std::runtime_error(
            "add classes before exporting annotations");
    QDir output(QFileInfo(destination).absoluteFilePath());
    if (!QDir().mkpath(output.filePath("images")) ||
        !QDir().mkpath(output.filePath("masks")))
        throw std::runtime_error(
            "cannot create annotation export directories");
    QDir images(output.filePath("images"));
    QDir masks(output.filePath("masks"));

    QJsonArray samples;
    std::set<QString> used_images;
    std::set<QString> used_masks;
    bool exported_any = false;
    for (const auto& sample : binding.samples) {
        if (sample.image_paths.empty()) continue;
        if (ilabelled && sample.image_paths.size() != 1)
            throw std::runtime_error(
                "iLabelled export supports one image per sample");

        std::vector<std::string> exported_images;
        for (const auto& source : sample.image_paths) {
            const QString source_path = QString::fromStdString(source);
            const QString image_name = unique_destination(
                images, QFileInfo(source_path).fileName(), used_images);
            copy_file(source_path, images.filePath(image_name));
            exported_images.push_back(
                ("images/" + image_name).toStdString());
        }
        const QString preferred_mask =
            ilabelled
                ? QFileInfo(QString::fromStdString(
                    exported_images.front())).completeBaseName() + ".png"
                : QString::fromStdString(sample.sample_id) + ".png";
        const QString mask_name =
            unique_destination(masks, preferred_mask, used_masks);
        const bool has_mask = !sample.regions.empty();
        if (has_mask || (ilabelled && sample.annotation_state == "annotated")) {
            const auto mask = segmentation_annotation_image(sample);
            if (mask.isNull() || !mask.save(masks.filePath(mask_name), "PNG"))
                throw std::runtime_error("cannot export segmentation target");
        }
        exported_any = true;

        if (ilabelled) continue;
        samples.append(QJsonObject{
            {"sample_id", QString::fromStdString(sample.sample_id)},
            {"image_paths", strings_to_json(exported_images)},
            {"selected", sample.selected},
            {"mask_path", has_mask ? "masks/" + mask_name : QString{}},
            {"split", QString::fromStdString(sample.split)},
            {"split_manual", sample.split_manual},
            {"annotation_state",
                QString::fromStdString(sample.annotation_state)},
            {"quality_issues",
                strings_to_json(sample.quality_issues)}});
    }
    if (!exported_any)
        throw std::runtime_error(
            "no valid image/mask samples are available for export");
    if (ilabelled) {
        QJsonObject labels;
        for (int label = 0; label < static_cast<int>(binding.classes.size()); ++label) {
            labels[QString::number(label)] = QString::fromStdString(binding.classes[label].name);
        }
        write_object(output.filePath("label_map.json"), labels);
        return output.filePath("label_map.json");
    }
    QJsonArray classes;
    for (const auto& value : binding.classes) {
        classes.append(QJsonObject{
            {"id", QString::fromStdString(value.id)},
            {"name", QString::fromStdString(value.name)},
            {"color", QString::fromStdString(value.color)},
            {"visible", value.visible},
            {"locked", value.locked}});
    }
    write_object(output.filePath(NativeManifest), QJsonObject{
        {"format", "deep_learning_annotation_bundle"},
        {"task", "sg"},
        {"preprocessing", QJsonObject{
            {"normalize", binding.preprocessing.normalize},
            {"bgr_to_rgb", binding.preprocessing.bgr_to_rgb}}},
        {"split_settings", QJsonObject{
            {"strategy", QString::fromStdString(
                binding.split_settings.strategy)},
            {"train_percent",
                binding.split_settings.train_percent},
            {"validation_percent",
                binding.split_settings.validation_percent},
            {"test_percent",
                binding.split_settings.test_percent},
            {"seed", static_cast<double>(
                binding.split_settings.seed)}}},
        {"classes", classes},
        {"samples", samples}});
    return output.filePath(NativeManifest);
}

} // namespace

AnnotationImportStats AnnotationExchange::import_stats(
    const AnnotationImportResult& imported)
{
    AnnotationImportStats result;
    for (const auto& sample : imported.binding.samples) {
        result.image_count += static_cast<int>(sample.image_paths.size());
        if (!sample.regions.empty()) ++result.mask_count;
        if (sample.annotation_state == "unannotated")
            ++result.unannotated_count;
        if (!sample.quality_issues.empty()) ++result.review_count;
    }
    if (result.image_count == 0)
        result.image_count = static_cast<int>(imported.dataset.items.size());
    result.class_count = static_cast<int>(imported.binding.classes.size());
    result.review_count += imported.warnings.size();
    return result;
}

static AnnotationImportResult read_labelme_pairs(const QString& source, const QFileInfoList* bound) {
    const QDir root(source);
    AnnotationImportResult result;
    result.source = source;
    result.format_id = "labelme";
    result.dataset.directory = root.absolutePath().toStdString();
    AnnotationDocument document;
    QStringList names{"background"};
    QFileInfoList images;
    std::map<QString, QFileInfoList> records;
    std::map<QString, int> image_counts;
    for (const QFileInfo& file : root.entryInfoList(QDir::Files, QDir::Name)) {
        const QString stem = file.completeBaseName().toCaseFolded();
        if (file.suffix().compare("json", Qt::CaseInsensitive) == 0) {
            records[stem].append(file);
        } else if (!bound && QImageReader(file.absoluteFilePath()).canRead()) {
            images.append(file);
            ++image_counts[stem];
        }
    }
    if (bound) {
        images = *bound;
        for (const QFileInfo& image : images) { ++image_counts[image.completeBaseName().toCaseFolded()]; }
    }
    if (images.isEmpty()) {
        invalid_annotation(source, "No readable images found");
    }
    std::vector<int> labels;
    result.binding.classes = AnnotationClassResolver::resolve(document, labels);
    for (const QFileInfo& image : images) {
        TaskSampleBinding& sample = result.binding.samples.emplace_back();
        sample.image_paths = {image.absoluteFilePath().toStdString()};
        sample.sample_id = stable_sample_id(sample.image_paths);
        result.dataset.items.push_back({sample.image_paths.front(), {}, true, sample.sample_id});

        const QString stem = image.completeBaseName().toCaseFolded();
        const auto it = records.find(stem);
        if (it == records.end() || it->second.size() != 1 || image_counts.at(stem) != 1) {
            continue;
        }
        const QFileInfo& file = it->second.first();
        const QString context = file.fileName();
        const size_t previous_categories = document.categories.size();
        try {
            const QJsonObject object = read_object(file.absoluteFilePath());
            if (!object.value("flags").toObject().isEmpty()) {
                invalid_annotation(context, "Image flags cannot be preserved in segmentation");
            }
            const QSize size = QImageReader(image.absoluteFilePath()).size();
            if (size.isEmpty() || QFileInfo(required_string(object, "imagePath", context)).fileName() != image.fileName() ||
                object.value("imageWidth").toInt() != size.width() || object.value("imageHeight").toInt() != size.height()) {
                invalid_annotation(context, "Image name or dimensions do not match");
            }
            QImage target(size, QImage::Format_Grayscale8);
            if (target.isNull()) {
                invalid_annotation(context, "Cannot allocate segmentation mask");
            }
            target.fill(0);
            const QJsonArray shapes = required_array(object, "shapes", context);
            for (const QJsonValue& value : shapes) {
                const QJsonObject shape = value.toObject();
                const QString name = required_string(shape, "label", context);
                int label = names.indexOf(name);
                if (label < 0) {
                    if (names.size() >= 256 || name.trimmed().isEmpty() || name != name.trimmed() ||
                        names.contains(name, Qt::CaseInsensitive)) {
                        invalid_annotation(context, "Invalid, ambiguous or excess class name: " + name);
                    }
                    label = static_cast<int>(names.size());
                    names.append(name);
                    document.categories.push_back({QString("class-%1").arg(label), label, name});
                }
                if (label == 0) {
                    invalid_annotation(context, "Background is reserved");
                }
                paint_labelme_shape(shape, label, target, context);
            }
            std::vector<AnnotationClass> classes = AnnotationClassResolver::resolve(document, labels);
            if (shapes.isEmpty()) {
                confirm_empty_segmentation_annotation(sample);
            } else if (!commit_segmentation_mask(classes, sample, target)) {
                invalid_annotation(context, "Invalid segmentation mask");
            }
            result.binding.classes = std::move(classes);
        } catch (const std::runtime_error& error) {
            document.categories.resize(previous_categories);
            while (names.size() > static_cast<int>(previous_categories) + 1) {
                names.removeLast();
            }
            sample.regions.clear();
            sample.quality_issues.clear();
            sample.annotation_state = "unannotated";
            const QString message = QString::fromUtf8(error.what());
            result.warnings.append(message.startsWith(context + ": ") ? message : context + ": " + message);
        }
    }
    for (const auto& [stem, files] : records) {
        const int count = image_counts[stem];
        if (count != 1 || files.size() != 1) {
            for (const QFileInfo& file : files) {
                result.warnings.append(file.fileName() + (count == 0
                    ? ": No readable matching image" : ": Ambiguous image/JSON pair"));
            }
        }
    }
    return result;
}

AnnotationImportResult AnnotationExchange::import_labelme(const QString& source) {
    return read_labelme_pairs(source, nullptr);
}

TaskDatasetBinding AnnotationExchange::annotations_only(
    const QString& source, AnnotationExchangeFormat format, const TaskDatasetBinding& current) {
    TaskDatasetBinding updates;
    updates.classes = current.classes;
    if (current.samples.empty()) { return updates; }

    // Keep the receiving class order and IDs. Only successful pairs may add classes.
    const auto append = [&](const TaskSampleBinding& original, TaskSampleBinding& parsed,
                            const std::vector<AnnotationClass>& schema) {
        if (parsed.annotation_state != "annotated") { return; }
        auto classes = updates.classes;
        std::vector<int> labels(schema.size(), -1);
        for (const auto& region : parsed.regions) {
            for (const auto& run : region.vRun) {
                if (run.label <= 0 || static_cast<size_t>(run.label) >= schema.size()) { return; }
                labels[run.label] = 0;
            }
        }
        for (size_t i = 1; i < schema.size(); ++i) {
            if (labels[i] < 0) { continue; }
            AnnotationClass value = schema[i];
            const QString name = QString::fromStdString(value.name);
            const auto match = std::find_if(classes.begin(), classes.end(), [&](const AnnotationClass& item) {
                return name.compare(QString::fromStdString(item.name), Qt::CaseInsensitive) == 0;
            });
            if (match == classes.begin()) { return; }
            labels[i] = static_cast<int>(match - classes.begin());
            if (match == classes.end()) {
                if (classes.size() >= 256) { return; }
                value.id = QUuid::createUuid().toString(QUuid::WithoutBraces).toStdString();
                classes.push_back(std::move(value));
            }
        }
        for (auto& region : parsed.regions) {
            for (auto& run : region.vRun) { run.label = labels[run.label]; }
        }
        parsed.sample_id = original.sample_id;
        parsed.image_paths = original.image_paths;
        updates.classes = std::move(classes);
        updates.samples.push_back(std::move(parsed));
    };

    QFileInfoList images;
    std::vector<const TaskSampleBinding*> owners;
    std::map<QString, int> counts;
    for (const auto& sample : current.samples) {
        if (sample.image_paths.empty()) { continue; }
        const QFileInfo image(QString::fromStdString(sample.image_paths.front()));
        images.append(image);
        owners.push_back(&sample);
        ++counts[image.completeBaseName().toCaseFolded()];
    }
    if (images.isEmpty()) { return updates; }
    if (format == AnnotationExchangeFormat::LabelMe) {
        auto pairs = read_labelme_pairs(source, &images);
        for (size_t i = 0; i < owners.size(); ++i) {
            append(*owners[i], pairs.binding.samples[i], pairs.binding.classes);
        }
        return updates;
    }

    const QDir root(source);
    QDir masks(root);
    if (!masks.cd("Mask") && !masks.cd("masks")) {
        invalid_annotation(source, "Select a folder containing Mask or masks");
    }
    std::map<QString, QFileInfoList> files;
    for (const QFileInfo& file : masks.entryInfoList(QDir::Files | QDir::NoSymLinks)) {
        if (QImageReader(file.absoluteFilePath()).canRead()) {
            files[file.completeBaseName().toCaseFolded()].append(file);
        }
    }
    std::vector<AnnotationClass> schema;
    std::map<QString, QString> exported;
    if (root.exists(NativeManifest)) {
        const QJsonObject manifest = read_object(root.filePath(NativeManifest));
        for (const auto& value : required_array(manifest, "classes", source)) {
            schema.push_back(class_from_json(value.toObject()));
        }
        if (schema.empty() || schema.front().id != "background" || schema.size() > 256) {
            invalid_annotation(source, "Invalid Native class list");
        }
        for (const auto& value : required_array(manifest, "samples", source)) {
            const QJsonObject item = value.toObject();
            const QJsonArray paths = item.value("image_paths").toArray();
            if (paths.isEmpty()) { continue; }
            const QString stem = QFileInfo(paths.first().toString()).completeBaseName().toCaseFolded();
            const QString mask = QFileInfo(item.value("mask_path").toString()).completeBaseName().toCaseFolded();
            if (!exported.emplace(stem, mask).second) { exported[stem].clear(); }
        }
    } else if (current.classes.size() > 1) {
        schema = current.classes;
    }
    for (int i = 0; i < images.size(); ++i) {
        const QFileInfo& image = images.at(i);
        const QString stem = image.completeBaseName().toCaseFolded();
        if (counts[stem] != 1 || QImageReader(image.absoluteFilePath()).size().isEmpty()) { continue; }
        const QString key = exported.count(stem) ? exported.at(stem) : stem;
        auto found = files.find(key);
        if (found == files.end() && !key.isEmpty()) {
            found = files.find(QString::fromStdString(owners[i]->sample_id).toCaseFolded());
        }
        if (found == files.end() || found->second.size() != 1) { continue; }
        const QString path = found->second.first().absoluteFilePath();
        TaskSampleBinding parsed;
        parsed.image_paths = owners[i]->image_paths;
        try {
            std::vector<int> labels;
            AnnotationDocument document;
            document.samples.push_back({{}, {}, path});
            const auto classes = schema.empty() ? AnnotationClassResolver::resolve(document, labels) : schema;
            import_segmentation_annotation(classes, parsed, path, labels);
            append(*owners[i], parsed, classes);
        } catch (const std::runtime_error&) {
            continue;
        }
    }
    return updates;
}

AnnotationImportResult AnnotationExchange::import_auto(
    const QString& source)
{
    QString manifest;
    try {
        manifest = locate_manifest(source);
    } catch (const std::runtime_error&) {
        auto imported = AnnotationBindingMapper::map(
            make_default_annotation_codec_registry().read_auto(source));
        AnnotationImportResult result;
        result.dataset = std::move(imported.dataset);
        result.binding = std::move(imported.binding);
        result.format_id = std::move(imported.format_id);
        result.source = std::move(imported.source);
        result.warnings = std::move(imported.warnings);
        return result;
    }
    const QJsonObject object = read_object(manifest);
    if (object.value("format").toString() ==
        "deep_learning_annotation_bundle")
        return import_native(manifest);
    if (QFileInfo(manifest).fileName().compare(
            "label_map.json", Qt::CaseInsensitive) == 0)
        return import_ilabelled(manifest);
    throw std::runtime_error(
        "annotation format is not supported");
}

QString AnnotationExchange::export_task(
    const TaskDatasetBinding& binding,
    const QString& destination,
    AnnotationExchangeFormat format)
{
    for (const TaskSampleBinding& sample : binding.samples) {
        if (sample.image_paths.empty() || !sample.bbox_comps.empty() || sample.class_label >= 0) {
            throw std::runtime_error("Segmentation export requires images and cannot preserve boxes or classification labels.");
        }
    }
    if (format == AnnotationExchangeFormat::LabelMe) {
        return export_labelme(binding, destination);
    }
    return export_bundle(
        binding, destination,
        format ==
            AnnotationExchangeFormat::ILabelledSegmentation);
}

QString AnnotationExchange::format_name(
    AnnotationExchangeFormat format)
{
    if (format == AnnotationExchangeFormat::LabelMe) {
        return QStringLiteral("LabelMe");
    }
    return format == AnnotationExchangeFormat::StudioNative
        ? QStringLiteral("DeepLearning Studio bundle")
        : QStringLiteral("iLabelled segmentation export");
}

} // namespace studio
