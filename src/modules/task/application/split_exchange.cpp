#include "split_exchange.h"
#include "modules/task/application/task_sample_policy.h"

#include "task_workspace_service.h"

#include <QDir>
#include <QHash>
#include <QObject>
#include <stdexcept>

namespace studio {
namespace {

[[noreturn]] void reject(const QString& message) {
    throw std::invalid_argument(message.toStdString());
}

QStringList exchange_paths(const TaskSampleBinding& sample, const QString& root) {
    QStringList paths;
    for (const std::string& input : sample.image_paths) {
        QString path = QDir::fromNativeSeparators(QString::fromStdString(input));
        if (!root.isEmpty()) {
            const QString relative = QDir(root).relativeFilePath(path);
            if (!relative.startsWith("../")) { path = relative; }
        }
        paths.append(path);
    }
    return paths;
}

QString exported_split(const TaskSampleBinding& sample) {
    if (!sample.selected) { return QStringLiteral("exclude"); }
    if (sample.split == "validation") { return QStringLiteral("val"); }
    // The Split browser and statistics both present unassigned samples as Test.
    if (sample.split == "unassigned") { return QStringLiteral("test"); }
    return QString::fromStdString(sample.split);
}

} // namespace

QVector<SplitRecord> split_records(const TaskWorkspaceService& service, bool blank) {
    const QString root = QString::fromStdString(service.source_dataset().directory);
    const auto& samples = service.binding().samples;
    if (samples.empty()) { reject(QObject::tr("There are no samples to export.")); }
    QVector<SplitRecord> records;
    records.reserve(static_cast<int>(samples.size()));
    for (const TaskSampleBinding& sample : samples) {
        records.append(SplitRecord{QString::fromStdString(sample.sample_id), exchange_paths(sample, root),
                                   blank ? QString{} : exported_split(sample)});
    }
    return records;
}

SplitImport validate_split(const TaskWorkspaceService& service, const QVector<SplitRecord>& records) {
    const auto& samples = service.binding().samples;
    const QString root = QString::fromStdString(service.source_dataset().directory);
    const TaskSamplePolicy policy(service.task().task);
    if (records.isEmpty()) { reject(QObject::tr("The split file contains no samples.")); }

    QHash<QString, const SplitRecord*> by_id;
    by_id.reserve(records.size());
    for (const SplitRecord& record : records) {
        if (by_id.contains(record.sample_id)) {
            reject(QObject::tr("Repeated sample ID: %1").arg(record.sample_id));
        }
        by_id.insert(record.sample_id, &record);
    }

    SplitImport plan;
    plan.assignments.reserve(samples.size());
    for (const TaskSampleBinding& sample : samples) {
        const QString id = QString::fromStdString(sample.sample_id);
        const SplitRecord* record = by_id.take(id);
        if (!record) { reject(QObject::tr("Sample %1 is missing. Use exclude to omit it.").arg(id)); }
        if (record->image_paths != exchange_paths(sample, root)) {
            reject(QObject::tr("Image paths or their order changed for sample %1.").arg(id));
        }
        const QString& split = record->split;
        if (split == "exclude") {
            ++plan.excluded;
            plan.assignments.emplace_back("exclude");
            continue;
        }
        if (split == "train") {
            ++plan.train;
        } else if (split == "val") {
            ++plan.validation;
        } else if (split == "test") {
            ++plan.test;
        } else {
            reject(QObject::tr("Sample %1 requires train, val, test or exclude.").arg(id));
        }
        const std::string target = split == "val" ? "validation" : split.toStdString();
        policy.split_eligibility(sample).require(target);
        plan.assignments.push_back(target);
    }
    if (!by_id.isEmpty()) { reject(QObject::tr("Unknown sample ID: %1").arg(by_id.constBegin().key())); }
    if (plan.excluded == records.size()) { reject(QObject::tr("The split excludes every sample.")); }
    return plan;
}

void apply_split(TaskWorkspaceService& service, const QVector<SplitRecord>& records) {
    // Recheck the binding after the modal preview. All allocations precede the commit.
    SplitImport plan = validate_split(service, records);
    auto& samples = service.binding().samples;
    for (size_t i = 0; i < samples.size(); ++i) {
        TaskSampleBinding& sample = samples[i];
        sample.selected = plan.assignments[i] != "exclude";
        if (sample.selected) {
            sample.split.swap(plan.assignments[i]);
            sample.split_manual = true;
        }
    }
}

} // namespace studio
