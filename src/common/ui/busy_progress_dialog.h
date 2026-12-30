#pragma once

#include <QCloseEvent>
#include <QProgressDialog>

namespace studio {

// For operations without a cancellation contract or measurable progress.
class BusyProgressDialog final : public QProgressDialog {
public:
    BusyProgressDialog(const QString& message, QWidget* parent)
        : QProgressDialog(message, QString(), 0, 0, parent) {
        setWindowTitle(message);
        setWindowModality(Qt::ApplicationModal);
        setWindowFlags(Qt::Dialog | Qt::CustomizeWindowHint | Qt::WindowTitleHint);
        setCancelButton(nullptr);
        setMinimumDuration(0);
        setMinimumWidth(320);
        setAutoClose(false);
        setAutoReset(false);
    }

    void reject() override {}

protected:
    void closeEvent(QCloseEvent* event) override { event->ignore(); }
};

} // namespace studio
