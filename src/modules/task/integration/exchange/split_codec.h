#pragma once

#include "../../application/split_exchange.h"

namespace studio {

QVector<SplitRecord> read_split_file(const QString& path);
void write_split_file(const QString& path, const QVector<SplitRecord>& records);

} // namespace studio
