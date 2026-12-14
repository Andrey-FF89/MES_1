#!/usr/bin/env python3
"""
Генерация исторических рядов для MES-модуля (SQLite) + таблица смен.

Модель ряда по тегу: базовый уровень + медленный синусоидальный дрейф
+ AR(1)-шум + случайные блуждания + «аварийные» события (рампы/выбросы),
спроектированные так, чтобы параметр выходил за пороги регламента.

Запуск:  python3 scripts/gen_data.py [--days 7] [--step-s 60] [--seed 42] [--rebuild]
"""
import argparse
import random
import sqlite3
from datetime import datetime, timedelta, timezone
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parent.parent

# tag_id: base, amp_drift, period_h, sigma_ar, phi_proc (AR для прогноза), sigma_meas
TAG_PARAMS = {
    1: dict(base=85.0, amp=2.5, period_h=12.0, sigma=0.35, phi=0.92, phi_proc=0.55, sigma_meas=0.6),   # T101 °C, hi=92
    2: dict(base=5.3,  amp=0.4, period_h=8.0,  sigma=0.06, phi=0.90, phi_proc=0.55, sigma_meas=0.10),  # P201 бар, hi=6.5
    3: dict(base=18.5, amp=2.0, period_h=24.0, sigma=0.45, phi=0.88, phi_proc=0.55, sigma_meas=0.8),   # F301 м3/ч, lo=12
    4: dict(base=98.0, amp=0.5, period_h=16.0, sigma=0.12, phi=0.93, phi_proc=0.55, sigma_meas=0.25),  # C401 %,  lo=96.5
}

# Аварии: (tag_id, день_недели_0..6, час_start, длительность_мин, тип, амплитуда, направление)
FAULTS = [
    (1, 0, 10, 40, "ramp",  9.0, +1),   # разгон температуры выше hi=92
    (1, 1, 14, 30, "spike", 12.0, +1),  # короткий выброс
    (1, 2, 23, 50, "ramp",  9.5, +1),   # ночная авария
    (1, 4, 9,  35, "ramp",  8.5, +1),
    (2, 0, 15, 45, "ramp",  1.6, +1),   # давление выше hi=6.5
    (2, 3, 3,  60, "drift", 1.8, +1),
    (3, 1, 11, 50, "ramp",  8.0, -1),   # расход ниже lo=12
    (3, 5, 21, 40, "spike", 9.0, -1),
    (4, 2, 13, 90, "drift", 2.2, -1),   # концентрация ниже lo=96.5 (лаб.)
    (4, 6, 1,  70, "drift", 2.4, -1),
]


def gen_series(tag_id: int, n: int, step_s: int, rng: random.Random) -> np.ndarray:
    """Ряд = база + дрейф + AR(1)-процесс + MA(q)-шум датчика.

    Требования к «честности» ML-задачи (проверены численно):
      * y[t+H] НЕ должен быть точной линейной комбинацией L предыдущих
        отсчётов — иначе OLS даёт нулевую ошибку и сравнивать модели бессмысленно.
        Поэтому: (а) шум НЕ квантуется сеткой (квантованный ряд точно
        линейно-рекуррентен); (б) процесс — AR(1), а не AR(2)+L>=H+2
        (AR(2) при L>=H+2 также точно воспроизводится лаговой регрессией).
      * MA(q)-компонента шума датчика (скользящее среднее инноваций)
        непредсказуема на горизонте H: остаётся конечная ошибка прогноза,
        ridge регуляризует веса на 30 коррелированных лагах и выигрывает у OLS.
    """
    p = TAG_PARAMS[tag_id]
    rs = np.random.RandomState(1000 + tag_id)
    t = np.arange(n) * step_s / 3600.0  # часы
    y = p["base"] + p["amp"] * np.sin(2 * np.pi * t / p["period_h"] + tag_id)
    # AR(1)-компонента процесса
    noise = np.zeros(n)
    for i in range(1, n):
        noise[i] = p["phi_proc"] * noise[i - 1] + rs.normal(0, p["sigma"])
    y += noise
    # MA(q) измерительного канала: e_t + (e_{t-1}+...+e_{t-q+1})/q — white-ish,
    # но с локальной корреляцией; в конечнолаговом представлении не воспроизводится
    q = 4
    eps = rs.normal(0, p["sigma_meas"], n + q)
    ma = np.convolve(eps[:n], np.ones(q) / q, mode="valid")[:n] if False else \
        np.array([eps[i:i + q].mean() for i in range(n)])
    y += eps[q - 1:q - 1 + n] * 0.7 + ma * 0.3
    return y


def apply_faults(y: np.ndarray, start: datetime, step_s: int, tag_id: int) -> None:
    """Ин-place добавляет аварии в конец массива (день считается от start)."""
    for (fid, day, hour, dur_min, kind, amp, sgn) in FAULTS:
        if fid != tag_id:
            continue
        t0 = start + timedelta(days=day, hours=hour)
        i0 = int((t0 - start).total_seconds() // step_s)
        d = int(dur_min * 60 // step_s)
        if i0 + d >= len(y):
            continue
        lvl = y[i0]
        if kind == "ramp":       # линейный выход за норму + спад
            up = np.linspace(0, sgn * amp, d)
            down = np.linspace(sgn * amp, 0, d)
            y[i0:i0 + d] += up
            y[i0 + d:i0 + 2 * d] += down
        elif kind == "spike":    # резкий выброс на короткое время
            w = max(2, d // 4)
            y[i0:i0 + w] += sgn * amp
        elif kind == "drift":    # медленный дрейф с плато
            plateau = np.full(d, sgn * amp)
            ramp = np.linspace(0, sgn * amp, d // 2)
            plateau[: len(ramp)] = ramp
            y[i0:i0 + d] += plateau
            back = np.linspace(sgn * amp, 0, d)
            y[i0 + d:i0 + 2 * d] += back


def make_shifts(con: sqlite3.Connection, start: datetime, days: int) -> int:
    """Дневная 08–20, ночная 20–08. Таблица shift заполняется на весь период."""
    con.execute("DELETE FROM shift")
    crews = ["Бригада А", "Бригада Б", "Бригада В", "Бригада Г"]
    rows, k = [], 0
    day0 = (start - timedelta(hours=start.hour, minutes=start.minute)).replace(
        hour=0, minute=0, second=0, microsecond=0)
    cur = day0 + timedelta(hours=8)          # первая дневная смена
    end_period = start + timedelta(days=days)
    while cur < end_period:
        nxt = cur + timedelta(hours=12)
        stype = "D" if cur.hour == 8 else "N"
        rows.append((cur.isoformat(), nxt.isoformat(), stype, crews[k % 4]))
        cur, k = nxt, k + 1
    con.executemany(
        "INSERT INTO shift(start_ts, end_ts, shift_type, crew) VALUES (?,?,?,?)", rows)
    return len(rows)


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("--db", default=str(ROOT / "db" / "mes.sqlite"))
    ap.add_argument("--days", type=int, default=7)
    ap.add_argument("--step-s", type=int, default=60, help="шаг дискретизации, сек")
    ap.add_argument("--seed", type=int, default=42)
    ap.add_argument("--rebuild", action="store_true", help="очистить measurement")
    args = ap.parse_args()

    rng = random.Random(args.seed)
    con = sqlite3.connect(args.db)
    if con.execute("SELECT COUNT(*) FROM tag").fetchone()[0] == 0:
        raise SystemExit("БД не инициализирована — сначала запустите scripts/init_db.py")
    if args.rebuild:
        con.execute("DELETE FROM measurement")

    start = datetime(2026, 11, 6, 0, 0, 0, tzinfo=timezone.utc)  # пятница→; фикс. для воспроизводимости
    n = args.days * 24 * 3600 // args.step_s
    total = 0
    for tag_id in TAG_PARAMS:
        y = gen_series(tag_id, n, args.step_s, rng)
        apply_faults(y, start, args.step_s, tag_id)
        rows = []
        for i in range(n):
            ts = (start + timedelta(seconds=i * args.step_s)).isoformat(timespec="seconds")
            rows.append((tag_id, ts, round(float(y[i]), 3)))
        con.executemany("INSERT OR REPLACE INTO measurement(tag_id, ts, value) VALUES (?,?,?)", rows)
        total += len(rows)
    nsh = make_shifts(con, start, args.days)
    con.commit()
    print(f"OK: точек {total} ({n} x {len(TAG_PARAMS)} тегов, шаг {args.step_s} c, {args.days} сут), смен: {nsh}")
    con.close()


if __name__ == "__main__":
    main()
