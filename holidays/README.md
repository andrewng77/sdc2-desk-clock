# Singapore public holidays

`sg/YYYY.csv` (one file per year: `date,day,holiday`) is the official list of Singapore public holidays, fetched by `fetch_sg.py` from
data.gov.sg. `gen_table.py` turns it into the firmware's built-in table (`sg_table.h`, generated at build time). See `CLAUDE.md`,
"Add a holiday year".

## Attribution (Singapore Open Data Licence)

Contains information from Singapore Public Holidays (consolidated) accessed on 5 December 2026 from data.gov.sg
(https://data.gov.sg/collections/691/view) which is made available under the terms of the Singapore Open Data Licence version 1.0
(https://data.gov.sg/open-data-licence).

- Dataset: "Singapore Public Holidays (consolidated)", `d_8ef23381f9417e4d4254ee8b4dcdb176`, in collection 691 "Singapore Public
  Holidays", managed by the Ministry of Manpower.
- This project is not endorsed by, and has no official status with, the Ministry of Manpower, data.gov.sg or any Singapore
  Government agency.
- When you refresh the files with `fetch_sg.py`, update the access date above (and in `THIRD_PARTY_NOTICES.md` and
  `NOTICE-BINARY.md`).
