#!/usr/bin/env python3
"""
Инициализация БД MES-модуля: создание схемы + справочники (теги, пороги).
Запуск:  python3 scripts/init_db.py [--db db/mes.sqlite]
Идемпотентно: таблицы создаются IF NOT EXISTS, справочники — UPSERT.
"""
import argparse
import sqlite3
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent

# id, name, unit, description, lo, hi, warn_lo, warn_hi
TAGS = [
    (1, "T101", "°C",   "Температура реактора R-101 (датчик)",      78.0, 92.0, 80.0, 90.0),
    (2, "P201", "бар",  "Давление в колонне К-201 (датчик)",        4.2,  6.5,  4.5,  6.2),
    (3, "F301", "м3/ч", "Расход сырья на насосе Н-301 (датчик)",    12.0, 25.0, 14.0, 23.0),
    (4, "C401", "%",    "Концентрация продукта (лаб. анализ)",      96.5, 99.5, 97.0, 99.0),
]

def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("--db", default=str(ROOT / "db" / "mes.sqlite"))
    args = ap.parse_args()

    db_path = Path(args.db)
    db_path.parent.mkdir(parents=True, exist_ok=True)
    con = sqlite3.connect(db_path)
    con.executescript((ROOT / "db" / "schema.sql").read_text(encoding="utf-8"))

    con.executemany(
        """INSERT INTO tag(id, name, unit, description) VALUES (?,?,?,?)
           ON CONFLICT(id) DO UPDATE SET name=excluded.name, unit=excluded.unit,
                                         description=excluded.description""",
        [(t[0], t[1], t[2], t[3]) for t in TAGS],
    )
    con.executemany(
        """INSERT INTO threshold(tag_id, lo, hi, warn_lo, warn_hi) VALUES (?,?,?,?,?)
           ON CONFLICT(tag_id) DO UPDATE SET lo=excluded.lo, hi=excluded.hi,
                 warn_lo=excluded.warn_lo, warn_hi=excluded.warn_hi""",
        [(t[0], t[4], t[5], t[6], t[7]) for t in TAGS],
    )
    con.commit()
    n = con.execute("SELECT COUNT(*) FROM tag").fetchone()[0]
    print(f"OK: схема создана, тегов: {n}. БД: {db_path}")
    con.close()

if __name__ == "__main__":
    main()
