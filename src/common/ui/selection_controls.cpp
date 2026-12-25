#include "common/ui/selection_controls.h"

#include <QApplication>
#include <QAbstractSpinBox>
#include <QComboBox>
#include <QHelpEvent>
#include <QKeyEvent>
#include <QListView>
#include <QStyledItemDelegate>
#include <QToolTip>

namespace studio {
namespace {

class ChoiceRowDelegate final : public QStyledItemDelegate {
public:
    explicit ChoiceRowDelegate(QObject* parent) : QStyledItemDelegate(parent) {}
    QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override {
        QSize size = QStyledItemDelegate::sizeHint(option, index);
        size.setHeight(qMax(size.height(), qMax(30, option.fontMetrics.height() + 12)));
        return size;
    }
};

class SelectionControls final : public QObject {
public:
    explicit SelectionControls(QObject* parent) : QObject(parent) {}

protected:
    bool eventFilter(QObject* watched, QEvent* event) override {
        if (event->type() == QEvent::Polish) {
            QAbstractSpinBox* spin = qobject_cast<QAbstractSpinBox*>(watched);
            if (spin) {
                spin->setProperty("studioNoSpinButtons", spin->buttonSymbols() == QAbstractSpinBox::NoButtons);
            }
            QComboBox* combo = qobject_cast<QComboBox*>(watched);
            if (combo) {
                QAbstractItemView* view = combo->view();
                // Only replace Qt's built-in popup. Business-owned views and delegates survive.
                if (qstrcmp(view->metaObject()->className(), "QComboBoxListView") == 0
                    && qstrcmp(combo->itemDelegate()->metaObject()->className(), "QComboBoxDelegate") == 0) {
                    QListView* list = new QListView(combo);
                    list->setProperty("studioComboPopup", true);
                    list->setTextElideMode(Qt::ElideRight);
                    list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
                    list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
                    combo->setView(list);
                    combo->setItemDelegate(new ChoiceRowDelegate(combo));
                    view = list;
                }
                view->setProperty("studioComboPopup", true);
                view->setMouseTracking(true);
            }
            return false;
        }
        if (event->type() != QEvent::KeyPress && event->type() != QEvent::ToolTip) {
            return false;
        }
        QWidget* widget = qobject_cast<QWidget*>(watched);
        QComboBox* combo = nullptr;
        for (QWidget* parent = widget; parent; parent = parent->parentWidget()) {
            combo = qobject_cast<QComboBox*>(parent);
            if (combo) {
                break;
            }
        }
        if (!combo || !combo->isEnabled()) {
            return false;
        }
        QAbstractItemView* view = combo->view();
        const bool popup = view->isVisible();
        QModelIndex index = popup ? view->currentIndex() : QModelIndex();
        QPoint position = combo->mapToGlobal(QPoint(0, combo->height()));
        if (event->type() == QEvent::KeyPress) {
            QKeyEvent* key = static_cast<QKeyEvent*>(event);
            if (key->key() != Qt::Key_I || key->modifiers() != Qt::AltModifier) {
                return false;
            }
            if (popup && index.isValid()) {
                position = view->viewport()->mapToGlobal(view->visualRect(index).bottomLeft());
            }
        } else {
            QHelpEvent* help = static_cast<QHelpEvent*>(event);
            position = help->globalPos();
            if (popup && widget == view->viewport()) {
                index = view->indexAt(help->pos());
                if (!index.isValid() || index.data(Qt::ToolTipRole).isValid()) {
                    return false;
                }
            } else if (widget != combo || !combo->toolTip().isEmpty()) {
                return false;
            }
        }
        const QString text = popup && index.isValid() ? index.data(Qt::DisplayRole).toString() : combo->currentText();
        if (text.isEmpty()) {
            return false;
        }
        QToolTip::showText(position, text, popup ? view->viewport() : combo);
        return true;
    }
};

} // namespace

void install_selection_controls(QApplication& application) {
    application.installEventFilter(new SelectionControls(&application));
}

} // namespace studio
