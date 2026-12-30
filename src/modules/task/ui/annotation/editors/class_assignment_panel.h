#pragma once

#include <QFrame>
#include <functional>
#include <string>

class QLabel;
class QListWidget;
class QMenu;
class QPushButton;

namespace studio {

class ClassAssignmentPanel final : public QFrame {
public:
    ClassAssignmentPanel(QWidget* parent, const QString& hint, const QString& empty_text,
                         const QString& assign_text, bool fixed_classes = false);
    QMenu* append_class_actions(QMenu& menu, int current_label);

    QListWidget* classes;
    QLabel* empty_hint;
    QPushButton* assign;
    std::function<void()> add_requested;
    std::function<void(int)> assign_requested;
    std::function<void(const std::string&, int)> move_requested;
    std::function<void(const std::string&)> remove_requested;
};

} // namespace studio
