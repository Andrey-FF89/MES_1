#pragma once
#include <QDateTime>
#include <QString>
#include <QVector>

struct TagInfo {
    int id = 0;
    QString name, unit, description;
    double lo = 0.0, hi = 0.0, warnLo = 0.0, warnHi = 0.0;
    bool hasWarn = false;
};

struct Point {
    qint64 ms = 0;   // epoch millis (UTC)
    double v = 0.0;
};
using Series = QVector<Point>;

struct ShiftInfo {
    int id = 0;
    QDateTime start, end;
    QString type;    // D / N
    QString crew;
};

inline QDateTime parseIso(const QString &s) {
    return QDateTime::fromString(s, Qt::ISODateWithMs);
}
