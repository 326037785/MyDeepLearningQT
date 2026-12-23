#include "modules/label_analysis/ui/sg_feature_histogram_plot.h"
#include <QPainter>
#include <QPainterPath>
#include <QPalette>
#include <QPen>
#include <algorithm>
#include <cmath>
#include <utility>

namespace studio {
SgFeatureHistogramPlot::SgFeatureHistogramPlot(QWidget* parent):QWidget(parent) {
    setMinimumHeight(230);
    setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Expanding);
}
void SgFeatureHistogramPlot::set_distribution(const SgDistribution& value) {
    distribution_=value;
    update();
}
void SgFeatureHistogramPlot::paintEvent(QPaintEvent*) {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.fillRect(rect(),palette().base());
    const QRectF plot(54,32,std::max(1,width()-76),std::max(1,height()-78));
    const QColor foreground=palette().color(QPalette::Text);
    painter.setPen(QPen(foreground,1));
    painter.drawLine(plot.bottomLeft(),plot.bottomRight());
    painter.drawLine(plot.bottomLeft(),plot.topLeft());

    const jocelin::statistics::Histogram* first=nullptr;
    double y_max=0;
    for (const SgDistributionRow& row:distribution_.groups) {
        if (!row.histogram.has_value()) { continue; }
        if (first==nullptr) { first=&*row.histogram; }
        for (double frequency:row.histogram->frequencies) {
            y_max=std::max(y_max,frequency);
        }
    }
    if(first==nullptr || y_max<=0) {
        painter.setPen(foreground);
        painter.drawText(plot.toRect(),Qt::AlignCenter,tr("No valid observations"));
        return;
    }
    const size_t bins=first->frequencies.size();
    for(int tick=1;tick<=4;++tick) {
        const double y=plot.bottom()-tick*plot.height()/4.0;
        painter.setPen(QPen(foreground,0.5,Qt::DotLine));
        painter.setOpacity(0.2);
        painter.drawLine(QPointF(plot.left(),y),QPointF(plot.right(),y));
        painter.setOpacity(1);
        painter.setPen(foreground);
        painter.drawText(QRectF(2,y-9,46,18),Qt::AlignRight|Qt::AlignVCenter,
                         QString::number(y_max*tick/4.0,'g',2));
    }
    painter.drawText(QRectF(plot.left(),plot.bottom()+8,plot.width()/2,20),
                     Qt::AlignLeft,QString::number(first->edges.front(),'g',5));
    painter.drawText(QRectF(plot.left()+plot.width()/2,plot.bottom()+8,plot.width()/2,20),
                     Qt::AlignRight,QString::number(first->edges.back(),'g',5));

    const QColor colors[]={QColor(45,111,202),QColor(217,131,48)};
    const bool single=distribution_.groups.size()==1;
    for(size_t series=0;series<distribution_.groups.size();++series) {
        const SgDistributionRow& row=distribution_.groups[series];
        if(!row.histogram.has_value()) { continue; }
        const QColor color=colors[series%2];
        const std::vector<double>& frequencies=row.histogram->frequencies;
        if(single) {
            painter.setPen(Qt::NoPen);
            painter.setBrush(QColor(color.red(),color.green(),color.blue(),110));
            for(size_t i=0;i<frequencies.size();++i) {
                const double x=plot.left()+static_cast<double>(i)/bins*plot.width();
                const double next=plot.left()+static_cast<double>(i+1)/bins*plot.width();
                const double y=plot.bottom()-frequencies[i]/y_max*plot.height();
                painter.drawRect(QRectF(x+0.5,y,std::max(0.0,next-x-1),plot.bottom()-y));
            }
        } else {
            QPainterPath curve;
            for(size_t i=0;i<frequencies.size();++i) {
                const double x=plot.left()+(static_cast<double>(i)+0.5)/bins*plot.width();
                const double y=plot.bottom()-frequencies[i]/y_max*plot.height();
                if(i==0) { curve.moveTo(x,y); }
                else { curve.lineTo(x,y); }
            }
            painter.setPen(QPen(color,2));
            painter.setBrush(Qt::NoBrush);
            painter.drawPath(curve);
        }
        QString group;
        switch(row.group) {
        case SgAnalysisGroup::TrainVal: group=tr("Train + Val"); break;
        case SgAnalysisGroup::Train: group=tr("Train"); break;
        case SgAnalysisGroup::Val: group=tr("Val"); break;
        case SgAnalysisGroup::Test: group=tr("Test"); break;
        }
        painter.setPen(QPen(color,3));
        const int label_x=static_cast<int>(plot.left())+static_cast<int>(series)*132;
        painter.drawLine(label_x,14,label_x+16,14);
        painter.setPen(foreground);
        painter.drawText(label_x+22,20,group);
    }
}
}
