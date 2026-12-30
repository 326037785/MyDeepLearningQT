#pragma once

#include <common/model/model_list.h>
#include <QStringList>

namespace studio {

class TaskWorkspaceService;

QStringList training_source_issues(const TaskWorkspaceService& service,
                                   const jocelin::model::ModelEntry& model, const QString& mode);

} // namespace studio
