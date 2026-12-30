#pragma once

#include <QStringList>
#include <QVector>
#include <string>
#include <vector>

namespace studio {

class TaskWorkspaceService;

struct SplitRecord {
    QString sample_id;
    QStringList image_paths;
    QString split;
};

struct SplitImport {
    int train = 0;
    int validation = 0;
    int test = 0;
    int excluded = 0;
    std::vector<std::string> assignments;
};

QVector<SplitRecord> split_records(const TaskWorkspaceService& service, bool blank);
SplitImport validate_split(const TaskWorkspaceService& service, const QVector<SplitRecord>& records);
void apply_split(TaskWorkspaceService& service, const QVector<SplitRecord>& records);

} // namespace studio
