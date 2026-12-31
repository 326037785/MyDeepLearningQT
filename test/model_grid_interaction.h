#pragma once

#include <QApplication>
#include <QKeyEvent>
#include <QMenu>
#include <QMouseEvent>
#include <QTimer>
#include <QTreeWidget>
#include <stdexcept>

namespace model_grid {

inline void key(QTreeWidget* grid, int key, Qt::KeyboardModifiers modifiers = Qt::NoModifier) {
    QKeyEvent press(QEvent::KeyPress, key, modifiers);
    QApplication::sendEvent(grid, &press);
}

inline void click(QTreeWidget* grid, int row, int column, Qt::KeyboardModifiers modifiers = Qt::NoModifier,
                  const QString& branch = {}) {
    const QModelIndex index = grid->model()->index(row, column);
    grid->scrollTo(index);
    const QRect cell = grid->visualRect(index);
    QPoint point = cell.center();
    if (!branch.isEmpty()) {
        point.setX(cell.right() - 8);
        QTimer::singleShot(0, grid, [branch] {
            QMenu* menu = qobject_cast<QMenu*>(QApplication::activePopupWidget());
            if (!menu) {
                return;
            }
            for (QAction* action : menu->actions()) {
                if (action->text().endsWith(" · " + branch)) {
                    menu->setActiveAction(action);
                    QKeyEvent enter(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
                    QApplication::sendEvent(menu, &enter);
                    return;
                }
            }
            menu->close();
        });
    }
    QMouseEvent press(QEvent::MouseButtonPress, point, Qt::LeftButton, Qt::LeftButton, modifiers);
    QMouseEvent release(QEvent::MouseButtonRelease, point, Qt::LeftButton, Qt::NoButton, modifiers);
    QApplication::sendEvent(grid->viewport(), &press);
    QApplication::sendEvent(grid->viewport(), &release);
    if (!branch.isEmpty() && grid->model()->index(row, column).data(Qt::UserRole).toString() != branch) {
        throw std::runtime_error("Model grid did not activate the requested weight");
    }
}

} // namespace model_grid
