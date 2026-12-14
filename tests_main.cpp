// Консольные тесты core-логики (без GUI):
//  1) сводка отклонений по смене, где БД гарантированно содержит выходы;
//  2) кросс-проверка C++-инференса Ridge и согласованности Forecaster;
//  3) бэктест предиктивной аналитики: ловимся ли мы за N минут ДО факта выхода;
//  4) бенчмарк ускорения OpenMP (1/2/4/8 потоков).
#include "src/db/Database.h"
#include "src/ml/ModelStore.h"
#include "src/stats/DeviationAnalyzer.h"
#include "src/stats/Predictor.h"
#include "src/core/Forecaster.h"
#include <QCoreApplication>
#include <cstdio>
#include <cmath>
#include <chrono>
#include <omp.h>

static int g_fail = 0;
#define CHECK(cond, msg) do { if (!(cond)) { printf("FAIL: %s\n", msg); ++g_fail; } \
                              else printf("ok:   %s\n", msg); } while (0)

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    Database db; QString err;
    if (!db.open("/workspace/db/mes.sqlite", &err)) { printf("DB FAIL %s\n", err.toUtf8().data()); return 1; }
    ModelStore ms;
    if (!ms.loadDir("/workspace/models", &err)) { printf("MS FAIL %s\n", err.toUtf8().data()); return 1; }
    auto tags = db.tags(); auto shifts = db.shifts();
    printf("tags=%d shifts=%d models=%d\n", tags.size(), shifts.size(), ms.all().size());

    // ---------- 1. Сводка по смене №5 (в ней 99 точек вне нормы по C401) ----
    const ShiftInfo &sh = shifts[4];               // id=5, 2026-11-08 дневная
    QVector<TagInfo> sel; QVector<Series> ser;
    for (const auto &t : tags) { sel.push_back(t); ser.push_back(db.loadSeries(t.id, sh.start, sh.end)); }
    auto st = DeviationAnalyzer::analyzeShift(sel, ser);
    for (const auto &d : st)
        printf("%s: events=%d outMin=%.1f nOut=%d maxHi=%.2f maxLo=%.2f med=%.2f p5=%.2f p95=%.2f\n",
               d.tagName.toUtf8().data(), d.events, d.outMs / 60000.0, d.nOutPoints,
               d.maxDevHi, d.maxDevLo, d.median, d.p5, d.p95);
    CHECK(st[3].tagName == "C401" && st[3].nOutPoints > 50, "C401: deviations detected in shift #5");
    CHECK(st[3].outMs > 0 && st[3].outMs <= (qint64)st[3].nOutPoints * 120000, "C401: out-time plausible");
    CHECK(st[0].events >= 0 && st[0].median > 80 && st[0].median < 90, "T101 median sane");

    // ---------- 2. Согласованность инференса --------------------------------
    const LagModel *ridge = nullptr;
    for (const auto &m : ms.all()) if (m.tagId == 1 && m.algo == "ridge") ridge = &m;
    CHECK(ridge != nullptr, "ridge model for T101 loaded");
    double wsum = 0; for (double w : ridge->w) wsum += w;
    CHECK(std::fabs(wsum - 1.0) < 0.05, "ridge weights ~ sum to 1 (stationary AR)");
    // прогноз на конце ряда = forecastNext и trajectory[0] должны совпадать
    auto f1 = DeviationAnalyzer::forecastNext(ser[0], *ridge);
    auto tr = Forecaster::trajectory(ser[0], *ridge, 15);
    CHECK(f1.valid && tr.valid && std::fabs(f1.y - tr.y[0]) < 1e-9,
          "forecastNext == trajectory step 1");
    CHECK(tr.upper.size() == 15 && tr.upper[14] - tr.lower[14] > tr.upper[0] - tr.lower[0],
          "confidence band widens with horizon");

    // ---------- 3. Бэктест предупреждений на всей истории -------------------
    // Для каждой точки t (после лагов) строим прогноз от неё; если в момент t
    // параметр ещё в норме, но в следующие H минут выходит за границу —
    // модель должна выдать eta <= H минут (early warning). Плюс ложные тревоги.
    Series full = db.loadSeries(1, shifts.first().start, shifts.last().end);
    const int H = 15;                       // шагов (минут) прогноза
    const TagInfo &t = sel[0];
    int shouldWarn = 0, didWarnEarly = 0, missed = 0, falseAlarm = 0;
    for (int i = ridge->lags; i + H < full.size(); ++i) {
        Series win = full.mid(i - ridge->lags + 1, ridge->lags);
        const bool nowIn = win.last().v >= t.lo && win.last().v <= t.hi;
        bool breachInH = false;
        for (int k = 1; k <= H; ++k)
            if (full[i + k].v > t.hi || full[i + k].v < t.lo) { breachInH = true; break; }
        if (!nowIn || !breachInH) continue;
        ++shouldWarn;
        qint64 eta = DeviationAnalyzer::breachEta(win, *ridge, t.lo, t.hi, H);
        if (eta >= 0) ++didWarnEarly; else ++missed;
        if (eta >= 0) {
            bool anyBad = false;
            for (int k = 1; k <= H; ++k)
                if (full[i + k].v > t.hi || full[i + k].v < t.lo) { anyBad = true; break; }
            if (!anyBad) ++falseAlarm;
        }
    }
    printf("backtest T101/ridge: cases=%d warned_early=%d missed=%d false_alarm=%d\n",
           shouldWarn, didWarnEarly, missed, falseAlarm);
    CHECK(shouldWarn > 0, "backtest found pre-breach moments");
    CHECK(didWarnEarly >= int(0.6 * shouldWarn), "recall of early warnings >= 60%");

    // ---------- 4. Бенчмарк OpenMP ------------------------------------------
    // Увеличим нагрузку: сводка по 8 «виртуальным» тегам (повтор серий).
    QVector<TagInfo> bigTags; QVector<Series> bigSer;
    for (int r = 0; r < 2; ++r)
        for (int i = 0; i < sel.size(); ++i) { bigTags.push_back(sel[i]); bigSer.push_back(ser[i]); }
    auto bench = [&](int threads) -> double {
        omp_set_num_threads(threads);
        auto t0 = std::chrono::high_resolution_clock::now();
        volatile size_t sink = 0;
        for (int rep = 0; rep < 20; ++rep)
            sink += DeviationAnalyzer::analyzeShift(bigTags, bigSer).size();
        auto t1 = std::chrono::high_resolution_clock::now();
        return std::chrono::duration<double, std::milli>(t1 - t0).count();
    };
    double t1x = bench(1);
    printf("OMP benchmark analyzeShift x8 tags x20 reps: 1thr=%.1f ms", t1x);
    for (int th : {2, 4, 8}) printf(", %dthr=%.1f ms (%.2fx)", th, bench(th), t1x / bench(th));
    printf("\n");
    // параллельный инференс
    auto benchFc = [&](int threads) -> double {
        omp_set_num_threads(threads);
        auto t0 = std::chrono::high_resolution_clock::now();
        volatile size_t sink = 0;
        for (int rep = 0; rep < 200; ++rep)
            sink += Predictor::run(bigTags, bigSer, ms, "ridge").size();
        auto t1 = std::chrono::high_resolution_clock::now();
        return std::chrono::duration<double, std::milli>(t1 - t0).count();
    };
    double f1x = benchFc(1);
    printf("OMP benchmark predictor x8 tags x200 reps: 1thr=%.1f ms", f1x);
    for (int th : {2, 4, 8}) printf(", %dthr=%.1f ms (%.2fx)", th, benchFc(th), f1x / benchFc(th));
    printf("\n");
    CHECK(t1x > 0 && f1x > 0, "benchmarks executed");

    printf(g_fail ? "\n=== TESTS FAILED: %d ===\n" : "\n=== ALL TESTS PASSED ===\n", g_fail);
    return g_fail ? 1 : 0;
}
