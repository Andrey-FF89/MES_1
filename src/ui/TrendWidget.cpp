#include "TrendWidget.h"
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
    bandUpper_ = new QLineSeries(&chart_);
    bandLower_ = new QLineSeries(&chart_);
    band_ = new QAreaSeries(bandLower_, bandUpper_);

    hiLine_->setName("Верхний порог");
    loLine_->setName("Нижний порог");
    hiLine_->setPen(QPen(QColor(200, 40, 40), 1.2, Qt::DashLine));
    loLine_->setPen(QPen(QColor(200, 40, 40), 1.2, Qt::DashLine));
    fcLine_->setName("Прогноз");
    fcLine_->setPen(QPen(QColor(30, 90, 220), 1.8, Qt::DashDotLine));
    band_->setName("Зона 95% (прогноз)");
    band_->setColor(QColor(30, 90, 220, 45));
    band_->setBorderColor(QColor(30, 90, 220, 0));
    bandUpper_->setColor(QColor(30, 90, 220, 0));
    bandLower_->setColor(QColor(30, 90, 220, 0));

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
    band_->attachAxis(axisX_);
    band_->attachAxis(axisY_);
    setChart(&chart_);
}

void TrendWidget::setTag(const TagInfo &tag) {
    tag_ = tag;
    hiLine_->setName(QString("Порог %1").arg(tag.hi));
    loLine_->setName(QString("Порог %1").arg(tag.lo));
    chart_.setTitle(QString("%1 [%2]  регламент: %3…%4")
                    .arg(tag.name, tag.unit).arg(tag.lo).arg(tag.hi));
}

void TrendWidget::rebuildOutShading(const Series &s, double lo, double hi) {
    for (QAreaSeries *a : outBands_) { chart_.removeSeries(a); delete a; }
    outBands_.clear();
    const double yLo = axisY_->min(), yHi = axisY_->max();
    int i = 0;
    while (i < s.size()) {
        if (s[i].v <= hi && s[i].v >= lo) { ++i; continue; }
        int j = i;                                   // участок [i..j) вне нормы
        while (j < s.size() && (s[j].v > hi || s[j].v < lo)) ++j;
        auto *up = new QLineSeries(&chart_);
        auto *dn = new QLineSeries(&chart_);
        up->setColor(Qt::transparent); dn->setColor(Qt::transparent);
        for (int k = i; k < j; ++k) {
            up->append(double(s[k].ms), std::max(s[k].v, hi));
            dn->append(double(s[k].ms), std::min(s[k].v, lo));
        }
        if (j - i == 1) {   // одиночная точка — продублируем для области
            up->append(double(s[i].ms) + 1, std::max(s[i].v, hi));
            dn->append(double(s[i].ms) + 1, std::min(s[i].v, lo));
        }
        auto *area = new QAreaSeries(dn, up);
        area->setName(j == i + 1 ? QString() : QStringLiteral("Выход за регламент"));
        area->setColor(QColor(220, 50, 50, 70));
        area->setBorderColor(QColor(220, 50, 50, 0));
        chart_.addSeries(area);
        area->attachAxis(axisX_); area->attachAxis(axisY_);
        outBands_.push_back(area);
        i = j;
    }
    Q_UNUSED(yLo); Q_UNUSED(yHi);
}

void TrendWidget::setData(const Series &actual,
                          const QVector<double> &fcY,
                          const QVector<double> &fcUpper,
                          const QVector<double> &fcLower,
                          qint64 endMs, qint64 stepMs) {
    if (actual.isEmpty()) {
        actual_->clear(); fcLine_->clear();
        bandUpper_->clear(); bandLower_->clear();
        return;
    }
    // --- прореживание для отрисовки (не более ~2000 точек)
    const int maxPts = 2000;
    const int stride = std::max(1, int(actual.size()) / maxPts);
    actual_->clear();
    for (int i = 0; i < actual.size(); i += stride)
        actual_->append(double(actual[i].ms), actual[i].v);
    actual_->setName(tag_.name + " факт");

    qint64 t0 = actual.first().ms, t1 = actual.last().ms;
    const qint64 tFcEnd = endMs + qint64(fcY.size()) * stepMs;
    axisX_->setRange(QDateTime::fromMSecsSinceEpoch(t0, Qt::UTC),
                     QDateTime::fromMSecsSinceEpoch(std::max(t1, tFcEnd), Qt::UTC));

    // --- Y-диапазон (сначала! — используется в затенении)
    double ymin = tag_.lo, ymax = tag_.hi;
    for (const Point &p : actual) { ymin = std::min(ymin, p.v); ymax = std::max(ymax, p.v); }
    for (int i = 0; i < fcY.size(); ++i) {
        if (i < fcUpper.size()) ymax = std::max(ymax, fcUpper[i]);
        if (i < fcLower.size()) ymin = std::min(ymin, fcLower[i]);
    }
    const double pad = (ymax - ymin) * 0.07 + 1e-9;
    axisY_->setRange(ymin - pad, ymax + pad);

    // --- пороги горизонтальными линиями
    hiLine_->clear(); loLine_->clear();
    const qint64 xEnd = std::max(t1, tFcEnd);
    hiLine_->append(double(t0), tag_.hi); hiLine_->append(double(xEnd), tag_.hi);
    loLine_->append(double(t0), tag_.lo); loLine_->append(double(xEnd), tag_.lo);

    // --- затенение участков выхода за норму
    rebuildOutShading(actual, tag_.lo, tag_.hi);

    // --- прогноз + зона доверия
    fcLine_->clear(); bandUpper_->clear(); bandLower_->clear();
    if (!fcY.isEmpty() && endMs > 0) {
        for (int i = 0; i < fcY.size(); ++i) {
            const double tx = double(endMs + qint64(i + 1) * stepMs);
            fcLine_->append(tx, fcY[i]);
            if (i < fcUpper.size()) bandUpper_->append(tx, fcUpper[i]);
            if (i < fcLower.size()) bandLower_->append(tx, fcLower[i]);
        }
        // соединить факт с прогнозом
        fcLine_->insert(0, QPointF(double(t1), actual.last().v));
    }
}
