#!/usr/bin/env python3
"""Fetch Singapore public holidays from data.gov.sg into holidays/sg/<year>.csv (one file per year).

Source: data.gov.sg collection 691 "Singapore Public Holidays", consolidated dataset
d_8ef23381f9417e4d4254ee8b4dcdb176 (the official MOM list as open data). Stdlib only.

  python3 holidays/fetch_sg.py            # write every year the dataset has (existing files are only replaced if changed)
  python3 holidays/fetch_sg.py --check    # fetch and report differences, write nothing

The firmware build generates its built-in table from whatever years are in holidays/sg/ with holidays/gen_table.py.
Every record is validated (4-digit year, YYYY-MM-DD date) before it is used in a path, files are only ever written inside
holidays/sg, and the run fails if the answer holds fewer records than its own result.total (a truncated page).
"""
import csv, io, json, os, re, sys, urllib.request
from collections import defaultdict

URL = ("https://data.gov.sg/api/action/datastore_search"
       "?resource_id=d_8ef23381f9417e4d4254ee8b4dcdb176&limit=1000")
OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "sg")


DATE = re.compile(r"[0-9]{4}-[0-9]{2}-[0-9]{2}")


def parse(d):
    """data.gov.sg answer (already JSON-decoded) -> {year: [(date, day, name)]}; SystemExit on anything unexpected."""
    if not d.get("success"):
        raise SystemExit("data.gov.sg answered success=false")
    res = d["result"]
    recs = res["records"]
    if int(res.get("total", len(recs))) > len(recs):
        raise SystemExit(f"data.gov.sg holds {res['total']} records but sent {len(recs)}: truncated, not writing anything")
    years = defaultdict(list)
    for rec in recs:
        date, name = str(rec["date"]).strip()[:10], str(rec["holiday"]).strip()
        if not DATE.fullmatch(date) or not name:
            raise SystemExit(f"unexpected record: {rec}")
        years[date[:4]].append((date, str(rec.get("day", "")).strip(), name))
    return years


def fetch():
    req = urllib.request.Request(URL, headers={"User-Agent": "deskclock-holidays/1"})
    with urllib.request.urlopen(req, timeout=30) as r:
        return parse(json.load(r))


def path_for(year):
    """holidays/sg/<year>.csv; the year is 4 digits (parse checked it) and the result must lie inside OUT."""
    if not re.fullmatch(r"[0-9]{4}", year):
        raise SystemExit(f"bad year {year!r}")
    p = os.path.join(OUT, f"{year}.csv")
    if os.path.dirname(os.path.realpath(p)) != os.path.realpath(OUT):
        raise SystemExit(f"refusing to write outside {OUT}")
    return p


def render(rows):
    b = io.StringIO()
    w = csv.writer(b, lineterminator="\n")
    w.writerow(["date", "day", "holiday"])
    for r in sorted(set(rows)):
        w.writerow(r)
    return b.getvalue()


def main():
    check = "--check" in sys.argv
    os.makedirs(OUT, exist_ok=True)
    for year, rows in sorted(fetch().items()):
        p, new = path_for(year), render(rows)
        old = open(p).read() if os.path.exists(p) else None
        state = "same" if old == new else ("new" if old is None else "CHANGED")
        print(f"{year}: {len(set(rows))} holidays, {state}")
        if not check and old != new:
            open(p, "w").write(new)


if __name__ == "__main__":
    main()
