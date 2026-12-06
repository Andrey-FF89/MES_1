#include "Database.h"
#include <QSqlQuery>
#include <QSqlError>
#include <QDateTime>

bool Database::open(const QString &path, QString *err) {
    db_ = QSqlDatabase::addDatabase("QSQLITE");
    db_.setDatabaseName(path);
    if (!db_.open()) { if (err) *err = db_.lastError().text(); return false; }
    return true;
}

QVector<TagInfo> Database::tags() {
    QVector<TagInfo> out;
    QSqlQuery q(db_);
    q.exec("SELECT t.id, t.name, t.unit, t.description, th.lo, th.hi,"
           " th.warn_lo, th.warn_hi FROM tag t LEFT JOIN threshold th"
           " ON th.tag_id = t.id ORDER BY t.id");
    while (q.next()) {
        TagInfo ti;
        ti.id = q.value(0).toInt();
        ti.name = q.value(1).toString();
        ti.unit = q.value(2).toString();
        ti.description = q.value(3).toString();
        ti.lo = q.value(4).toDouble();
        ti.hi = q.value(5).toDouble();
        ti.hasWarn = !q.value(6).isNull() && !q.value(7).isNull();
        ti.warnLo = q.value(6).toDouble();
        ti.warnHi = q.value(7).toDouble();
        out.push_back(ti);
    }
    return out;
}

QVector<ShiftInfo> Database::shifts() {
    QVector<ShiftInfo> out;
    QSqlQuery q(db_);
    q.exec("SELECT id, start_ts, end_ts, shift_type, crew FROM shift ORDER BY start_ts");
    while (q.next()) {
        ShiftInfo s;
        s.id = q.value(0).toInt();
        s.start = parseIso(q.value(1).toString());
        s.end = parseIso(q.value(2).toString());
        s.type = q.value(3).toString();
        s.crew = q.value(4).toString();
        out.push_back(s);
    }
    return out;
}

Series Database::loadSeries(int tagId, const QDateTime &from, const QDateTime &to) {
    Series out;
    QSqlQuery q(db_);
    q.prepare("SELECT ts, value FROM measurement WHERE tag_id=? AND ts>=? AND ts<=?"
              " ORDER BY ts");
    q.addBindValue(tagId);
    q.addBindValue(from.toString(Qt::ISODateWithMs));
    q.addBindValue(to.toString(Qt::ISODateWithMs));
    q.exec();
    while (q.next()) {
        Point p;
        p.ms = parseIso(q.value(0).toString()).toMSecsSinceEpoch();
        p.v = q.value(1).toDouble();
        out.push_back(p);
    }
    return out;
}
