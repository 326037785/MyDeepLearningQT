#include "split_codec.h"

#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QObject>
#include <QSaveFile>
#include <yaml-cpp/yaml.h>

#include <stdexcept>

namespace studio {
namespace {

[[noreturn]] void fail(const QString& message) {
    throw std::runtime_error(message.toStdString());
}

bool is_yaml(const QString& path) {
    const QString suffix = QFileInfo(path).suffix().toLower();
    if (suffix == "yaml" || suffix == "yml") { return true; }
    if (suffix == "json") { return false; }
    fail(QObject::tr("Choose a .json, .yaml or .yml file."));
}

// The schema has a fixed depth. Never recursively expand arbitrary YAML aliases.
QJsonObject yaml_object(const YAML::Node& node) {
    if (!node.IsMap()) { fail(QObject::tr("Expected a YAML mapping.")); }
    QJsonObject result;
    for (const auto& field : node) {
        const QString key = QString::fromStdString(field.first.Scalar());
        if (result.contains(key)) { fail(QObject::tr("Duplicate field: %1").arg(key)); }
        const YAML::Node& value = field.second;
        if (key == "image_paths" && value.IsSequence()) {
            QJsonArray paths;
            for (const auto& item : value) {
                if (!item.IsScalar()) { fail(QObject::tr("Expected an image path.")); }
                paths.append(QString::fromStdString(item.Scalar()));
            }
            result.insert(key, paths);
        } else if (value.IsScalar()) {
            result.insert(key, QString::fromStdString(value.Scalar()));
        } else {
            fail(QObject::tr("Invalid value for %1.").arg(key));
        }
    }
    return result;
}

QJsonArray read_samples(const QByteArray& bytes, bool yaml) {
    if (yaml) {
        const auto documents = YAML::LoadAll(bytes.toStdString());
        if (documents.size() == 1 && documents.front().IsMap() && documents.front().size() == 1) {
            const YAML::Node samples = documents.front()["samples"];
            if (samples.IsSequence()) {
                QJsonArray rows;
                for (const auto& row : samples) { rows.append(yaml_object(row)); }
                return rows;
            }
        }
    } else {
        QJsonParseError error;
        const QJsonDocument document = QJsonDocument::fromJson(bytes, &error);
        if (error.error != QJsonParseError::NoError) {
            fail(QObject::tr("JSON error at byte %1: %2").arg(error.offset).arg(error.errorString()));
        }
        const QJsonObject root = document.object();
        if (root.size() == 1 && root.value("samples").isArray()) {
            return root.value("samples").toArray();
        }
    }
    fail(QObject::tr("Expected one document containing only the samples array."));
}

QByteArray encode(const QVector<SplitRecord>& records, bool yaml) {
    if (yaml) {
        YAML::Emitter out;
        out << YAML::BeginMap << YAML::Key << "samples" << YAML::Value << YAML::BeginSeq;
        for (const SplitRecord& row : records) {
            out << YAML::BeginMap << YAML::Key << "sample_id" << YAML::Value
                << YAML::DoubleQuoted << row.sample_id.toStdString()
                << YAML::Key << "image_paths" << YAML::Value << YAML::BeginSeq;
            for (const QString& path : row.image_paths) {
                out << YAML::DoubleQuoted << path.toStdString();
            }
            out << YAML::EndSeq << YAML::Key << "split" << YAML::Value
                << YAML::DoubleQuoted << row.split.toStdString() << YAML::EndMap;
        }
        out << YAML::EndSeq << YAML::EndMap;
        if (!out.good()) { fail(QString::fromStdString(out.GetLastError())); }
        return QByteArray(out.c_str()) + '\n';
    }
    QJsonArray samples;
    for (const SplitRecord& row : records) {
        samples.append(QJsonObject{{"sample_id", row.sample_id},
                                   {"image_paths", QJsonArray::fromStringList(row.image_paths)},
                                   {"split", row.split}});
    }
    return QJsonDocument(QJsonObject{{"samples", samples}}).toJson();
}

} // namespace

QVector<SplitRecord> read_split_file(const QString& path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) { fail(file.errorString()); }
    const QByteArray bytes = file.readAll();
    if (file.error() != QFile::NoError) { fail(file.errorString()); }
    const QJsonArray samples = read_samples(bytes, is_yaml(path));
    QVector<SplitRecord> records;
    records.reserve(samples.size());
    for (const QJsonValue& value : samples) {
        const QJsonObject row = value.toObject();
        const QJsonArray paths = row.value("image_paths").toArray();
        SplitRecord record{row.value("sample_id").toString(), {}, row.value("split").toString()};
        if (row.size() != 3 || record.sample_id.isEmpty() || paths.isEmpty() || !row.value("split").isString()) {
            fail(QObject::tr("Sample %1 requires sample_id, image_paths and split.").arg(records.size() + 1));
        }
        for (const QJsonValue& item : paths) {
            if (item.toString().isEmpty()) { fail(QObject::tr("Invalid image path for %1.").arg(record.sample_id)); }
            record.image_paths.append(item.toString());
        }
        records.append(std::move(record));
    }
    return records;
}

void write_split_file(const QString& path, const QVector<SplitRecord>& records) {
    const QByteArray bytes = encode(records, is_yaml(path));
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit()) {
        fail(file.errorString());
    }
}

} // namespace studio
