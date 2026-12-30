#pragma once

#include <common/model/model_list.h>
#include <QFrame>

class QLabel;
class QProgressBar;
class QPushButton;

namespace studio {

struct TrainingProgress;
class LossChart;

class TrainingMonitor final : public QFrame {
public:
    explicit TrainingMonitor(QWidget* parent);
    void reset(const jocelin::model::ModelEntry* model = nullptr);
    void restore(const jocelin::model::ModelEntry* model, const jocelin::model::ModelEntry* selected, int epochs);
    void begin(const jocelin::model::ModelEntry* model, int epochs);
    void update_progress(const TrainingProgress& value);
    void set_state(const QString& state);
    QString state() const;
    QPushButton* stop = nullptr;
    QPushButton* pause = nullptr;
    QPushButton* resume = nullptr;
    QPushButton* run_details = nullptr;

private:
    QLabel* state_ = nullptr;
    QLabel* epoch_ = nullptr;
    QLabel* loss_ = nullptr;
    QLabel* validation_loss_ = nullptr;
    QLabel* metric_ = nullptr;
    QProgressBar* progress_ = nullptr;
    LossChart* chart_ = nullptr;
};

} // namespace studio
