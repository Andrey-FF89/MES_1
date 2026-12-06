#include "TrendWidget.h"
#include <QtCharts/QSplineSeries>
#include <QDateTime>
#include <algorithm>



TrendWidget::TrendWidget(QWidget *parent) : QChartView(parent) {
    chart_.setAnimationOptions(QChart::NoAnimation);
    chart_.legend()->setVisible(true);
    chart_.legend()->setAlignment(Qt::AlignBottom);
    setRenderHint(QPainter::Antialiasing);

    axisX_ = new QDateTimeAxis(&chart_);
    axisX_->setFormat("hh:mm");
    axisX_->setTitleText("Время (UTC)");
    axisY_ = new QValueAxis(&chart_);
    chart_.addAxis(axisX_, Qt::AlignBottom);
    chart_.addAxis(axisY_, Qt::AlignLeft);

    actual_ = new QLineSeries(&chart_);
    hiLine_ = new QLineSeries(&chart_);
    loLine_ = new QLineSeries(&chart_);
    fcLine_ = new QLineSeries(&chart_);
    band_upper_ = new QLineSeries(&chart_);
    band_lower_ = new QLineSeries(&chart_);
    band_ = new QAreaSeries(band_lower_, band_upper_);

    hiLine_->setColor(QColor(200, 40, 40));
    hiLine_->setPen(QPen(QColor(200,40,40), 1.2, Qt::DashLine));
    loLine_->setColor(QColor(200, 40, 40));
    loLine_->setPen(QPen(QColor(200,40,40), 1.2, Qt::DashLine));
    fcLine_->setColor(QColor(30, 90, 220));
    fcLine_->setPen(QPen(QColor(30,90,220), 1.5, Qt::DashDotLine));
    band_->setColor(QColor(30, 90, 220, 50));
    band_->setBorderColor(QColor(30, 90, 220, 0));
    band_upper_->setColor(QColor(30, 90, 220, 0));
    band_lower_->setColor(QColor(30, 90, 220, 0));

    chart_.addSeries(actual_);
    chart_.addSeries(hiLine_);
    chart_.addSeries(loLine_);
    chart_.addSeries(band_);
    chart_.addSeries(fcLine_);
    for (QAbstractSeries *ss : {static_cast<QAbstractSeries*>(actual_),
                                static_cast<QAbstractSeries*>(hiLine_),
                                static_cast<QAbstractSeries*>(loLine_),
                                static_cast<QAbstractSeries*>(fcLine_)}) {
        ss->attachAxis(axisX_); ss->attachAxis(axisY_);
    }
    // зона доверия использует те же оси (polygon по x-ms)
    band_->attachAxis(axisX_);
    band_->attachAxis(axisY_);
    setChart(&chart_);
}

void TrendWidget::setTag(const TagInfo &tag) {
    tag_ = tag;
    hiLine_->setName(QString("Порог %1").arg(tag.hi));
    loLine_->setName(QString("Порог %1").arg(tag.lo));
    chart_.setTitle(QString("%1 [%2]  регламент: %3…%4")
                    .arg(tag.name, tag.unit)
                    .arg(tag.lo).arg(tag.hi));
}

void TrendWidget::setData(const Series &actual,
                          const QVector<QPointF> &fcY,
                          qint64 endMs, int horizonMin, double sigma) {
    actualData_ = actual;
    if (actual.isEmpty()) { actual_->clear(); return; }

    // --- прореживание для отрисовки (не более ~2000 точек)
    const int maxPts = 2000;
    const int stride = std::max(1, int(actual.size()) / maxPts);
    actual_->clear();
    for (int i = 0; i < actual.size(); i += stride)
        actual_->append(double(actual[i].ms), actual[i].v);
    actual_->setName(tag_.name + " факт");

    qint64 t0 = actual.first().ms, t1 = actual.last().ms;
    axisX_->setRange(QDateTime::fromMSecsSinceEpoch(t0, Qt::UTC),
                     QDateTime::fromMSecsSinceEpoch(t1 + horizonMin * 60000LL, Qt::UTC));

    // --- пороги горизонтальными линиями поверх всего диапазона X
    hiLine_->clear(); loLine_->clear();
    hiLine_->append(double(t0), tag_.hi); hiLine_->append(double(t1 + horizonMin * 60000LL), tag_.hi);
    loLine_->append(double(t0), tag_.lo); loLine_->append(double(t1 + horizonMin * 60000LL), tag_.lo);

    // --- Y-диапазон с запасом
    double ymin = tag_.lo, ymax = tag_.hi;
    for (const Point &p : actual) { ymin = std::min(ymin, p.v); ymax = std::max(ymax, p.v); }
    for (const QPointF &pf : fcY) { ymin = std::min(ymin, pf.y() - 1.96*sigma); ymax = std::max(ymax, pf.y() + 1.96*sigma); }
    double pad = (ymax - ymin) * 0.07 + 1e-9;
    axisY_->setRange(ymin - pad, ymax + pad);

    // --- маркеры выхода за норму (подсветка): отдельная точечная серия
    for (auto *m : outMarkers_) { chart_.removeSeries(m); delete m; }
    outMarkers_.clear();
    auto *mk = new QLineSeries(&chart_);
    mk->setColor(Qt::transparent);
    mk->setPointsVisible(true);
    mk->setMarkerSize(6);
    QColor bad(220, 50, 50, 180);
    for (const Point &p : actual)
        if (p.v > tag_.hi || p.v < tag_.lo) {
            mk->append(double(p.ms), p.v);
            mk->setColor(bad);
        }
    mk->setName("Выход за регламент");
    chart_.addSeries(mk);
    mk->attachAxis(axisX_); mk->attachAxis(axisY_);
    outMarkers_.push_back(mk);

    // --- прогноз + зона доверия
    fcLine_->clear();
    band_upper_->clear(); band_lower_->clear();
    if (!fcY.isEmpty() && endMs > 0) {
        fcLine_->setName(QString("Прогноз (%1 мин)").arg(horizonMin));
        band_->setName("Зона 95%");
        band_upper_->clear(); band_lower_->clear();
        for (const QPointF &pf : fcY) {
            const qint64 tx = endMs + qint64(pf.x() * 60000.0);
            fcLine_->append(double(tx), pf.y());
            band_upper_->append(double(tx), pf.y() + 1.96 * sigma);
            band_lower_->append(double(tx), pf.y() - 1.96 * sigma);
        }
    }
}

void TrendWidget::rebuildBands() { /* reserved */ }
