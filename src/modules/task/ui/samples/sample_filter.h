#pragma once

#include <QWidget>
#include <QSet>
#include <functional>
#include <string>

class QToolButton;

namespace studio {
struct TaskSampleBinding;
class TaskWorkspaceService;

struct SampleFilterState {
    QSet<QString> splits;
    QSet<QString> classes;
    QString search;
};

struct TaskSampleFilters {
    SampleFilterState annotation;
    SampleFilterState split;
    SampleFilterState inference;
    SampleFilterState results;
};

class SampleFilter final : public QWidget {
public:
    explicit SampleFilter(QWidget* parent);
    void bind(TaskWorkspaceService* service, SampleFilterState* state);
    void refresh_classes();
    bool matches(const TaskSampleBinding& sample) const;
    bool active() const;
    std::function<bool()> before_change;
    std::function<void()> changed;

private:
    void update_titles();
    void add_option(QToolButton* button, const QString& text, const QString& id);
    QToolButton* splits_;
    QToolButton* classes_;
    TaskWorkspaceService* service_ = nullptr;
    SampleFilterState local_;
    SampleFilterState* state_ = &local_;
    QSet<int> labels_;
};
} // namespace studio
