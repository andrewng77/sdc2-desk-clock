#!/usr/bin/env python3
"""Host test of holidays/gen_table.py: a known CSV gives the expected table, unknown names fail, Observed rows are skipped."""
import os, subprocess, sys, tempfile
HERE = os.path.dirname(os.path.abspath(__file__))
GEN = os.path.join(HERE, "..", "..", "holidays", "gen_table.py")
passed = failed = 0


def run(csvs, check):
    global passed, failed
    with tempfile.TemporaryDirectory() as d:
        for name, text in csvs.items():
            open(os.path.join(d, name), "w", encoding="utf-8").write("date,day,holiday\n" + text)
        out = os.path.join(d, "out.h")
        r = subprocess.run([sys.executable, "-I", GEN, out, d], capture_output=True, text=True)
        ok = check(r, open(out).read() if os.path.exists(out) else "")
    passed += bool(ok); failed += not ok
    return ok


def vals(h):
    import re
    return [int(x, 16) for x in re.findall(r"0x[0-9a-f]+", h)]


def pack(y, m, d, k): return y << 12 | m << 8 | d << 3 | k


# 1. known CSV -> expected packed table (sorted; Observed, none-scene, fixed and pre-2026 rows left out; curly apostrophe known)
run({"2026.csv": "2026-05-31,Sunday,Vesak Day\n2026-06-01,Monday,Vesak Day (Observed)\n2026-02-17,Tuesday,Chinese New Year\n"
                 "2026-01-01,Thursday,New Year’s Day\n2026-05-01,Friday,Labour Day\n2026-08-09,Sunday,National Day\n"
                 "2026-04-03,Friday,Good Friday\n2026-11-08,Sunday,Deepavali\n",
     "2025.csv": "2025-03-31,Monday,Hari Raya Puasa\n"},
    lambda r, h: r.returncode == 0 and vals(h)[:3] == [pack(2026, 2, 17, 0), pack(2026, 5, 31, 3), pack(2026, 11, 8, 4)]
    and "SG_MOVING_N = 3" in h)
# 2. all five moving holidays get their ids
run({"2027.csv": "2027-02-06,Saturday,Chinese New Year\n2027-03-10,Wednesday,Hari Raya Puasa\n2027-05-17,Monday,Hari Raya Haji\n"
                 "2027-05-20,Thursday,Vesak Day\n2027-10-28,Thursday,Deepavali\n"},
    lambda r, h: r.returncode == 0 and [v & 7 for v in vals(h)[:5]] == [0, 1, 2, 3, 4])
# 3. an unknown (renamed) holiday fails the build with a clear message
run({"2026.csv": "2026-02-17,Tuesday,Lunar New Year\n"},
    lambda r, h: r.returncode != 0 and "unknown holiday name" in r.stderr and "Lunar New Year" in r.stderr)
# 4. an unknown name in an old year fails too; an unknown (Observed) one as well
run({"2021.csv": "2021-02-12,Friday,Mystery Day\n"}, lambda r, h: r.returncode != 0)
run({"2026.csv": "2026-06-01,Monday,Mystery Day (Observed)\n"}, lambda r, h: r.returncode != 0)
# 5. Observed rows are skipped
run({"2026.csv": "2026-06-01,Monday,Vesak Day (Observed)\n2026-11-09,Monday,Deepavali (Observed)\n"},
    lambda r, h: r.returncode == 0 and "SG_MOVING_N = 0" in h)
# 6. a fixed holiday off its fixed date is noticed
run({"2026.csv": "2026-05-02,Saturday,Labour Day\n"}, lambda r, h: r.returncode != 0 and "fixed date" in r.stderr)
# 7. the real data builds, and contains 2026 and 2027
def real(r, h):
    import re
    return r.returncode == 0 and any(v >> 12 == 2026 for v in vals(h)) and any(v >> 12 == 2027 for v in vals(h))
with tempfile.TemporaryDirectory() as d:
    out = os.path.join(d, "o.h")
    r = subprocess.run([sys.executable, "-I", GEN, out], capture_output=True, text=True)
    ok = real(r, open(out).read() if os.path.exists(out) else "")
    passed += bool(ok); failed += not ok
# 8. holidays/fetch_sg.py (offline: parse / path_for on crafted answers; main() and fetch() are never called)
import importlib.util
sys.dont_write_bytecode = True
sp = importlib.util.spec_from_file_location("fetch_sg", os.path.join(HERE, "..", "..", "holidays", "fetch_sg.py"))
fs = importlib.util.module_from_spec(sp); sp.loader.exec_module(fs)
def rec(date, name="Vesak Day"): return {"date": date, "holiday": name, "day": "Sunday"}
def answer(recs, total=None, ok=True): return {"success": ok, "result": {"records": recs, "total": len(recs) if total is None else total}}
def fails(d):
    try: fs.parse(d)
    except SystemExit: return True
    return False
good = fs.parse(answer([rec("2026-05-31"), rec("2027-05-20")]))
checks = [sorted(good) == ["2026", "2027"], good["2026"][0][0] == "2026-05-31",
          not fails(answer([rec("2026-05-31")], total=1)),
          fails(answer([rec("2026-05-31")], total=2)),                 # truncated page
          fails(answer([rec("2026-05-31")], ok=False)),
          fails(answer([rec("../../x/2026-05-31")])), fails(answer([rec("2026/05/31")])), fails(answer([rec("20261-05-3")])),
          fails(answer([rec("2026-5-31")])), fails(answer([rec("20x6-05-31")])), fails(answer([rec("2026-05-31", " ")])),
          fails(answer([rec("../etc-2026-05-31")])),
          os.path.dirname(fs.path_for("2026")) == fs.OUT]
for bad in ("../x", "26", "20260", "2026/", "", "20 6", "\u0662026"):   # path_for refuses anything but 4 ASCII digits
    try: fs.path_for(bad); checks.append(False)
    except SystemExit: checks.append(True)
for c in checks:
    passed += bool(c); failed += not c
print(f"gen_table_test: {passed + failed} Tests {failed} Failures 0 Ignored")
sys.exit(1 if failed else 0)
