#pragma once

#include "modules/task/ui/samples/sample_filter.h"

#include <QAbstractItemView>
#include <QListWidget>
#include <QMenu>

#include <functional>
#include <string>
#include <vector>

namespace studio {

struct SampleBrowserEntry {
    std::string sample_id;
    QString image_path;
    QString display_name;
    QString annotation_state;
    QString split_state;
    QString tooltip;
    int source_index = -1;
};

class SampleBrowser final : public QListWidget {
public:
    explicit SampleBrowser(QWidget* parent = nullptr);

    SampleFilter* filter() const { return filter_; }
    void enable_annotation_actions(bool allow_export);
    void bind_filter(TaskWorkspaceService* service, SampleFilterState* state);
    void apply_filter(bool notify = true);
    void set_transient_sample_ids(const QSet<QString>& sample_ids,
                                  const QString& focus_sample_id = {});
    void clear_transient_sample_ids(bool apply = true);
    bool activate_sample_id(const QString& sample_id);
    int adjacent_row(int direction) const;
    std::vector<std::string> visible_sample_ids() const;
    void move_visible(int direction);
    std::function<void()> visibility_changed;

    void set_entries(const std::vector<SampleBrowserEntry>& entries);

    void update_entry_state(int source_index, const QString& display_name,
                            const QString& annotation_state, const QString& split_state,
                            const QString& tooltip = {});

    std::vector<std::string> selected_sample_ids() const;

    QString current_sample_id() const;

    int current_source_index() const;

    void set_current_sample_id(const QString& sample_id);

    void set_current_source_index(int source_index);

    void append_context_actions(QMenu& menu, const std::vector<std::string>& ids);

    std::function<bool(int, const QString&)> current_requested;
    std::function<void(const std::vector<std::string>&, const std::string&)>
        split_requested;
    std::function<void(QMenu&, const std::vector<std::string>&)>
        extend_context_menu;

private:
    void mousePressEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    bool annotation_selection_ = false;
    bool selection_press_ = false;
    void keyPressEvent(QKeyEvent* event) override;
    void export_samples(const std::vector<std::string>& ids);
    QToolButton* export_button_ = nullptr;
    int selection_anchor_ = -1;
    void set_current_row_silently(int row);

    SampleFilter* filter_;
    QToolButton* release_scope_ = nullptr;
    TaskWorkspaceService* service_ = nullptr;
    bool changing_current_ = false;
    int accepted_row_ = -1;
    bool transient_scope_active_ = false;
    QSet<QString> transient_sample_ids_;
    QString transient_focus_sample_id_;
};

} // namespace studio
