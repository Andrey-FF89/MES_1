#pragma once
#include <QtCharts/QChartView>
#include <QtCharts/QLineSeries>
#include <QtCharts/QDateTimeAxis>
#include <QtCharts/QLegend>
#include <QtCharts/QChart>
#include <QtCharts/QValueAxis>
#include <QtCharts/QAreaSeries>
#include "../common.h"

// Один график: тренд выбранного тега + пороги + подсветка участков выхода за
// норму (затенение) + прогнозная линия с 95%-зоной доверия.
class TrendWidget : public QChartView {
    Q_OBJECT
public:
    explicit TrendWidget(QWidget *parent = nullptr);

    void setTag(const TagInfo &tag);
    // forecast: траектория из Forecaster::Trajectory (y/upper/lower по шагам stepMs от endMs)
    void setData(const Series &actual,
                 const QVector<double> &fcY,
                 const QVector<double> &fcUpper,
                 const QVector<double> &fcLower,
                 qint64 endMs = 0, qint64 stepMs = 60000);

private:
    void rebuildOutShading(const Series &s, double lo, double hi);
    TagInfo tag_;
    QChart chart_;
    QDateTimeAxis *axisX_ = nullptr;
    QValueAxis *axisY_ = nullptr;
    QLineSeries *actual_ = nullptr;
    QLineSeries *hiLine_ = nullptr;
    QLineSeries *loLine_ = nullptr;
    QLineSeries *fcLine_ = nullptr;
    QLineSeries *bandUpper_ = nullptr;   // невидимые «крылья» зоны
    QLineSeries *bandLower_ = nullptr;
    QAreaSeries *band_ = nullptr;
    QVector<QAreaSeries*> outBands_;     // затенение участков вне нормы
};
