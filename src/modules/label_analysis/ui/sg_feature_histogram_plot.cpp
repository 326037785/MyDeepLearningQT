#include "modules/label_analysis/ui/sg_feature_histogram_plot.h"
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QToolTip>
#include <algorithm>
#include <cmath>

namespace studio {
namespace {
QString histogram_group(SgAnalysisGroup group) {
    switch (group) {
    case SgAnalysisGroup::TrainVal: return QObject::tr("Train + Val");
    case SgAnalysisGroup::Train: return QObject::tr("Train");
    case SgAnalysisGroup::Val: return QObject::tr("Val");
    case SgAnalysisGroup::Test: return QObject::tr("Test");
    }
    return {};
}
QRectF histogram_rect(const QWidget* view) {
    return QRectF(64, 58, std::max(1, view->width()-88), std::max(1, view->height()-124));
}
}
SgFeatureHistogramPlot::SgFeatureHistogramPlot(QWidget* parent) : QWidget(parent) {
    setMinimumHeight(250);
    setMouseTracking(true);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
}
void SgFeatureHistogramPlot::set_distribution(const SgDistribution& value) {
    distribution_ = value;
    update();
}
void SgFeatureHistogramPlot::paintEvent(QPaintEvent*) {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.fillRect(rect(), palette().base());
    const QRectF plot = histogram_rect(this);
    const QColor foreground = palette().color(QPalette::Text);
    painter.setPen(foreground);
    painter.drawText(QRectF(plot.left(), 31, plot.width(), 22), Qt::AlignLeft, tr("Share of valid regions (%) · dashed lines: medians"));
    const jocelin::statistics::Histogram* first = nullptr;
    double y_max = 0;
    const QColor colors[] = {QColor(60, 139, 237), QColor(234, 158, 65)};
    for (size_t series=0; series<distribution_.groups.size(); ++series) {
        const SgDistributionRow& row = distribution_.groups[series];
        const double left = plot.left() + series*plot.width()/distribution_.groups.size();
        painter.setPen(QPen(colors[series%2], 3));
        painter.drawLine(QPointF(left, 16), QPointF(left+18, 16));
        painter.setPen(foreground);
        painter.drawText(QRectF(left+24, 5, plot.width()/distribution_.groups.size()-26, 24), Qt::AlignLeft,
            tr("%1 · n=%2%3").arg(histogram_group(row.group)).arg(qulonglong(row.count))
                .arg(row.histogram ? QString() : tr(" · unavailable")));
        if (!row.histogram) { continue; }
        if (first == nullptr) { first = &*row.histogram; }
        for (double frequency : row.histogram->frequencies) { y_max = std::max(y_max, frequency); }
    }
    if (first == nullptr || y_max <= 0) {
        painter.drawText(plot, Qt::AlignCenter, tr("No valid observations\nChoose samples and click Analyze."));
        return;
    }
    y_max *= 1.1;
    for (int tick=0; tick<=4; ++tick) {
        const double y = plot.bottom()-tick*plot.height()/4.0;
        painter.setPen(QPen(palette().mid().color(), 0.5, Qt::DotLine));
        painter.drawLine(QPointF(plot.left(), y), QPointF(plot.right(), y));
        painter.setPen(foreground);
        painter.drawText(QRectF(2, y-9, 54, 18), Qt::AlignRight|Qt::AlignVCenter,
                         QString::number(y_max*tick*25, 'g', 3)+"%");
        const double x = plot.left()+tick*plot.width()/4.0;
        const double value = first->edges.front()+tick*(first->edges.back()-first->edges.front())/4.0;
        painter.drawText(QRectF(x-35, plot.bottom()+8, 70, 20), Qt::AlignCenter, QString::number(value, 'g', 4));
    }
    painter.drawText(QRectF(plot.left(), height()-28, plot.width(), 22), Qt::AlignCenter, feature_label_);
    for (size_t series=0; series<distribution_.groups.size(); ++series) {
        const SgDistributionRow& row = distribution_.groups[series];
        if (!row.histogram) { continue; }
        const QColor color = colors[series%2];
        const std::vector<double>& frequencies = row.histogram->frequencies;
        QPainterPath outline;
        outline.moveTo(plot.bottomLeft());
        for (size_t i=0; i<frequencies.size(); ++i) {
            const double x = plot.left()+double(i)/frequencies.size()*plot.width();
            const double next = plot.left()+double(i+1)/frequencies.size()*plot.width();
            const double y = plot.bottom()-frequencies[i]/y_max*plot.height();
            outline.lineTo(x, y);
            outline.lineTo(next, y);
        }
        outline.lineTo(plot.bottomRight());
        outline.closeSubpath();
        painter.setPen(QPen(color, 2));
        painter.setBrush(QColor(color.red(), color.green(), color.blue(), 45));
        painter.drawPath(outline);
        if (row.summary) {
            const double x = plot.left() + (row.summary->median-first->edges.front()) /
                (first->edges.back()-first->edges.front())*plot.width();
            painter.setPen(QPen(color, 1.5, Qt::DashLine));
            painter.drawLine(QPointF(x, plot.top()), QPointF(x, plot.bottom()));
        }
    }
}
void SgFeatureHistogramPlot::mouseMoveEvent(QMouseEvent* event) {
    const QRectF plot = histogram_rect(this);
    if (!plot.contains(event->localPos())) { QToolTip::hideText(); return; }
    QStringList lines;
    for (const SgDistributionRow& row : distribution_.groups) {
        if (!row.histogram) { lines.push_back(histogram_group(row.group)+tr(": unavailable")); continue; }
        const jocelin::statistics::Histogram& h = *row.histogram;
        const size_t bin = std::min(h.frequencies.size()-1,
            size_t((event->localPos().x()-plot.left())/plot.width()*h.frequencies.size()));
        lines.push_back(tr("%1 · [%2, %3%4: %5 regions (%6%)")
            .arg(histogram_group(row.group), QString::number(h.edges[bin], 'g', 6), QString::number(h.edges[bin+1], 'g', 6),
                 bin+1 == h.frequencies.size() ? "]" : ")")
            .arg(qulonglong(h.counts[bin])).arg(h.frequencies[bin]*100, 0, 'f', 2));
    }
    if (!lines.isEmpty()) { QToolTip::showText(event->globalPos(), lines.join("\n"), this); }
}
}
