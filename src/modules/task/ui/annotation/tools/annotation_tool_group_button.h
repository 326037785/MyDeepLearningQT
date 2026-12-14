#pragma once

#include <QActionGroup>
#include <QMenu>
#include <QSettings>
#include <QToolButton>
#include <functional>

namespace studio {

// The menu remembers a choice even while a different canvas tool is active.
class AnnotationToolGroupButton final : public QToolButton {
public:
    AnnotationToolGroupButton(QWidget* parent, const QString& key, const QString& title)
        : QToolButton(parent), key_("annotation/tools/" + key), title_(title),
          preferred_(QSettings(QSettings::defaultFormat(), QSettings::UserScope, "Jocelin", "DeepLearningStudio").value(key_).toString()),
          choices_(new QActionGroup(this)) {
        setCheckable(true);
        setProperty("iconTool", true);
        setPopupMode(QToolButton::MenuButtonPopup);
        setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        setIconSize(QSize(20, 20));
        setMenu(new QMenu(this));
        menu()->addSection(title);
        connect(this, &QToolButton::clicked, this, [this](bool checked) {
            if (checked && choices_->checkedAction()) {
                choices_->checkedAction()->trigger();
            }
        });
    }

    QAction* add_tool(const QString& id, const QString& label, const QString& caption,
                      const QIcon& icon, std::function<void()> activate = {}) {
        QAction* action = menu()->addAction(icon, label);
        action->setObjectName(id);
        action->setCheckable(true);
        choices_->addAction(action);
        const auto display = [this, action, caption] {
            action->setChecked(true);
            setText(caption);
            setIcon(action->icon());
            setToolTip(title_ + " · " + action->text());
            setAccessibleName(toolTip());
        };
        if (!choices_->checkedAction() || preferred_ == id) {
            display();
        }
        connect(action, &QAction::triggered, this, [this, display, id, activate] {
            display();
            setChecked(true);
            QSettings(QSettings::defaultFormat(), QSettings::UserScope, "Jocelin", "DeepLearningStudio").setValue(key_, id);
            if (activate) { activate(); }
        });
        return action;
    }

private:
    const QString key_;
    const QString title_;
    const QString preferred_;
    QActionGroup* choices_;
};

} // namespace studio
