#pragma once
#include <QSqlDatabase>
#include "../common.h"

class Database {
public:
    bool open(const QString &path, QString *err = nullptr);
    QVector<TagInfo> tags();
    QVector<ShiftInfo> shifts();
    Series loadSeries(int tagId, const QDateTime &from, const QDateTime &to);
private:
    QSqlDatabase db_;
};
