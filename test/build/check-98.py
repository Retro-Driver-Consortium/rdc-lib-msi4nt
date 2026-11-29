# SPDX-License-Identifier: MPL-2.0
# Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
"""Check an import manifest against the 98 FE, 98 SE and ME export matrix."""

import csv
import sys
from pathlib import Path


VERSIONS = ("98 FE", "98 SE", "ME")


def check(manifest, matrix):
    with Path(matrix).open(encoding="utf-8-sig", newline="") as stream:
        reader = csv.DictReader(stream)
        required = ("module", "name") + VERSIONS
        if not reader.fieldnames or any(k not in reader.fieldnames for k in required):
            raise ValueError("CSV requires columns: " + ", ".join(required))
        entries = {}
        for row in reader:
            key = (row["module"].strip().lower(), row["name"].strip())
            if key in entries:
                raise ValueError("duplicate CSV entry: " + "!".join(key))
            entries[key] = row
    total = failures = 0
    for number, line in enumerate(Path(manifest).read_text(encoding="ascii").splitlines(), 1):
        line = line.strip()
        if not line or line.startswith((";", "#")):
            continue
        if line.count("!") != 1 or not all(line.split("!")):
            raise ValueError("invalid import at line " + str(number))
        module, name = line.split("!")
        row = entries.get((module.lower(), name))
        values = [row[v].strip() if row else "absent" for v in VERSIONS]
        bad = row is None or any(not v or v.lower() == "missing" for v in values)
        total += 1
        failures += int(bad)
        print(line + ": " + "; ".join(v + "=" + (value or "absent")
                                        for v, value in zip(VERSIONS, values)))
    if not total:
        raise ValueError("empty import list")
    print("check-98: " + str(manifest) + ": " + str(total) + " imports, " +
          str(failures) + " failures")
    return int(failures != 0)


def main():
    if len(sys.argv) != 3:
        print("usage: check-98.py <imports list> <wdm9x.csv>", file=sys.stderr)
        return 1
    try:
        return check(*sys.argv[1:])
    except (OSError, ValueError, csv.Error, UnicodeError, TypeError) as error:
        print("check-98: " + str(error), file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
