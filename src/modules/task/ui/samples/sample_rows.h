#pragma once

#include <QAbstractItemView>
#include <QPersistentModelIndex>
#include <QSet>
#include <QStringList>

namespace studio {

// Keep matching rows alive when samples are added, removed or filtered.
// Both widget models support inserting a blank range in one operation.
inline QPersistentModelIndex reconcile_sample_rows(
    QAbstractItemView* view, const QStringList& keys, int role) {
    QAbstractItemModel* model = view->model();
    const QPersistentModelIndex anchor(view->indexAt(QPoint(2, 2)));
    if (model->rowCount() == 0) {
        if (!keys.isEmpty()) {
            model->insertRows(0, keys.size());
        }
        return anchor;
    }
    const QSet<QString> wanted(keys.begin(), keys.end());
    for (int end = model->rowCount(); end > 0;) {
        int first = end;
        while (first > 0 && !wanted.contains(model->index(first - 1, 0).data(role).toString())) {
            --first;
        }
        if (first < end) {
            model->removeRows(first, end - first);
        }
        end = first - 1;
    }
    int row = 0;
    while (row < keys.size() && row < model->rowCount()) {
        const QString existing = model->index(row, 0).data(role).toString();
        if (keys[row] == existing) {
            ++row;
            continue;
        }
        const int next = keys.indexOf(existing, row + 1);
        if (next < 0) {
            model->removeRow(row);
        } else {
            model->insertRows(row, next - row);
            row = next;
        }
    }
    if (row < keys.size()) {
        model->insertRows(row, keys.size() - row);
    } else if (row < model->rowCount()) {
        model->removeRows(row, model->rowCount() - row);
    }
    return anchor;
}

inline void restore_sample_anchor(QAbstractItemView* view, const QPersistentModelIndex& anchor) {
    if (anchor.isValid() && view->indexAt(QPoint(2, 2)) != anchor) {
        view->scrollTo(anchor, QAbstractItemView::PositionAtTop);
    }
}

} // namespace studio
