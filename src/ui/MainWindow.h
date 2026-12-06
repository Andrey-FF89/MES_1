#pragma once
#include <QMainWindow>
#include "../db/Database.h"
#include "../ml/ModelStore.h"
#include "TrendWidget.h"
#include "ShiftSummaryPanel.h"

class QListWidget; class QDateTimeEdit; class QComboBox; class QLabel;

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    MainWindow(Database &db, ModelStore &ms, QWidget *p = nullptr);
private slots:
    void refresh();                 // пересчёт по выбранному интервалу/тегам
    void exportCsv();
    void showCompare();
private:
    void buildUi();
    Database &db_;
    ModelStore &ms_;
    QVector<TagInfo> tags_;
    QVector<ShiftInfo> shifts_;

    QListWidget *tagList_ = nullptr;
    QDateTimeEdit *fromEd_ = nullptr, *toEd_ = nullptr;
    QComboBox *shiftBox_ = nullptr;
    QComboBox *modelBox_ = nullptr;
    TrendWidget *trend_ = nullptr;
    ShiftSummaryPanel *summary_ = nullptr;
    QLabel *forecastLabel_ = nullptr;
};
