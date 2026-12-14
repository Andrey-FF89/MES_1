#pragma once
#include <QSqlDatabase>
#include "../common.h"

struct AlarmRecord {
    int tagId = 0;
    QString kind;        // OUT_OF_SPEC | FORECAST_BREACH
    QDateTime ts;
    double value = 0.0;
    double thresholdHit = 0.0;
    QDateTime etaTs;     // для прогноза: ожидаемое время выхода
};

class Database {
public:
    bool open(const QString &path, QString *err = nullptr);
    QVector<TagInfo> tags();
    QVector<ShiftInfo> shifts();
    Series loadSeries(int tagId, const QDateTime &from, const QDateTime &to);
    bool logAlarm(const AlarmRecord &a, QString *err = nullptr);
    QVector<AlarmRecord> recentAlarms(int limit = 50);
private:
    QSqlDatabase db_;
};
