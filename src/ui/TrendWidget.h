#pragma once
#include <QtCharts/QChartView>
#include <QtCharts/QLineSeries>
#include <QtCharts/QDateTimeAxis>
#include <QtCharts/QLegend>
#include <QPolygonF>
#include <QLabel>
#include "../common.h"

#include <QtCharts/QChart>
#include <QtCharts/QValueAxis>
#include <QtCharts/QAreaSeries>

// Один график: тренд выбранного тега + пороги + подсветка выхода за норму
// + прогнозная линия с 95%-зоной доверия.
class TrendWidget : public QChartView {
    Q_OBJECT
public:
    explicit TrendWidget(QWidget *parent = nullptr);

    void setTag(const TagInfo &tag);
    void setData(const Series &actual,
                 const QVector<QPointF> &fcY = {},   // прогноз от t_end (минуты вперёд -> y)
                 qint64 endMs = 0, int horizonMin = 15, double sigma = 0.0);

private:
    void rebuildBands();
    TagInfo tag_;
    QChart chart_;
    QDateTimeAxis *axisX_ = nullptr;
    QValueAxis *axisY_ = nullptr;
    QLineSeries *actual_ = nullptr;      // фактический тренд
    QLineSeries *hiLine_ = nullptr;      // порог hi
    QLineSeries *loLine_ = nullptr;      // порог lo
    QLineSeries *fcLine_ = nullptr;      // прогноз
    QAreaSeries *band_ = nullptr;
    QLineSeries *band_upper_ = nullptr, *band_lower_ = nullptr;
    QVector<QLineSeries*> outMarkers_;   // маркеры точек вне нормы
    QVector<Point> actualData_;
};
