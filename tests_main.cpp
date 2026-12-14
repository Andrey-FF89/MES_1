#include "src/db/Database.h"
#include "src/ml/ModelStore.h"
#include "src/stats/DeviationAnalyzer.h"
#include <QCoreApplication>
#include <cstdio>
int main(int argc, char**argv){
    QCoreApplication app(argc, argv);
    Database db; QString err;
    if(!db.open("/workspace/db/mes.sqlite",&err)){printf("DB FAIL %s\n",err.toUtf8().data());return 1;}
    ModelStore ms;
    if(!ms.loadDir("/workspace/models",&err)){printf("MS FAIL %s\n",err.toUtf8().data());return 1;}
    auto tags = db.tags(); auto shifts = db.shifts();
    printf("tags=%d shifts=%d models=%d\n", tags.size(), shifts.size(), ms.all().size());
    const auto &sh = shifts.last();
    QVector<TagInfo> sel; QVector<Series> ser;
    for (const auto &t : tags){ sel.push_back(t); ser.push_back(db.loadSeries(t.id, sh.start, sh.end)); }
    printf("series sizes: %d %d %d %d\n", ser[0].size(),ser[1].size(),ser[2].size(),ser[3].size());
    auto st = DeviationAnalyzer::analyzeShift(sel, ser);
    for (const auto &d : st)
        printf("%s: events=%d outMin=%.1f maxHi=%.2f maxLo=%.2f med=%.2f\n",
               d.tagName.toUtf8().data(), d.events, d.outMs/60000.0, d.maxDevHi, d.maxDevLo, d.median);
    for (const LagModel &m : ms.all()) {
        if (m.tagId==1 && m.algo=="ridge") {
            auto f = DeviationAnalyzer::forecastNext(ser[0], m);
            qint64 eta = DeviationAnalyzer::breachEta(ser[0], m, sel[0].lo, sel[0].hi, 45);
            printf("ridge T101: pred=%.2f [%.2f..%.2f] eta_min=%lld\n",
                   f.y, f.lo, f.hi, eta/60000LL);
        }
    }
    return 0;
}
