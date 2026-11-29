#!/usr/bin/env python3
"""Stand-in for the qmcpack executable in the process-arm tests.

Usage: qmcpack_stub.py FIXTURE MODE INPUT

Reads INPUT, a complete QMCPACK input, and refuses one that still holds an
``@RGPOT_`` token, has no ``<project id="...">`` or does not hold exactly
one ``<qmc>`` section. It then writes ``ID.s000.scalar.dat`` into the
working directory: the FIXTURE series with every LocalEnergy raised by 1e-5
times the number in the section's ``rgpot-section N`` marker, so a test can
tell the sections of a pooled result apart.

MODE is one of

``ok``
    write the series.
``fail``
    write a marker line to standard error and exit with status 3.
``silent``
    exit with status 0 and write no scalar.dat.
``checkpoint``
    write the series and the ``ID.s000.config.h5`` and ``ID.s000.random.h5``
    a checkpointing section leaves. An input for a section after the first
    must then read those walkers back through ``<mcwalkerset
    fileroot="ROOT" .../>`` with ``ROOT.config.h5`` present, or the run
    exits with status 6. Such a continued section writes the series without
    its first two rows, the transient.
"""

from __future__ import annotations

import re
import sys
from pathlib import Path

OFFSET = 1.0e-5


def series(fixture: Path, offset: float, skip: int) -> str:
    lines = fixture.read_text(encoding="utf-8").splitlines()
    names = lines[0].lstrip("#").split()
    column = names.index("LocalEnergy")
    out = [lines[0]]
    for line in lines[1 + skip :]:
        fields = line.split()
        if not fields:
            continue
        fields[column] = repr(float(fields[column]) + offset)
        out.append("  ".join(fields))
    return "\n".join(out) + "\n"


def main() -> int:
    if len(sys.argv) != 4:
        print(__doc__, file=sys.stderr)
        return 2
    fixture, mode, deck_path = Path(sys.argv[1]), sys.argv[2], Path(sys.argv[3])
    deck = deck_path.read_text(encoding="utf-8")
    if "@RGPOT_" in deck:
        print("qmcpack stub: the input holds an unreplaced token", file=sys.stderr)
        return 4
    project = re.search(r'<project[^>]*\bid="([^"]+)"', deck)
    sections = re.findall(r"<qmc[\s>/]", deck)
    if project is None or len(sections) != 1:
        print(
            "qmcpack stub: the input needs a project id and exactly one qmc section",
            file=sys.stderr,
        )
        return 5
    marker = re.search(r"rgpot-section (\d+)", deck)
    index = int(marker.group(1)) if marker else 0
    root = f"{project.group(1)}.s000"

    if mode == "fail":
        print(
            "QMCPACK-STUB-STDERR-MARKER walker population collapsed",
            file=sys.stderr,
        )
        return 3
    if mode == "silent":
        return 0

    skip = 0
    if mode == "checkpoint":
        walkers = re.search(r'<mcwalkerset[^>]*\bfileroot="([^"]+)"', deck)
        if index > 0:
            if walkers is None or not Path(walkers.group(1) + ".config.h5").exists():
                print(
                    "qmcpack stub: a later section does not read the walkers back",
                    file=sys.stderr,
                )
                return 6
            if deck.index("<mcwalkerset") > deck.index("<qmc "):
                print("qmcpack stub: mcwalkerset follows the section", file=sys.stderr)
                return 6
            skip = 2
        elif walkers is not None:
            print("qmcpack stub: the first section reads walkers", file=sys.stderr)
            return 6
        Path(root + ".config.h5").write_bytes(b"stub walkers\n")
        Path(root + ".random.h5").write_bytes(b"stub random state\n")
    elif mode != "ok":
        print(f"qmcpack stub: unknown mode {mode}", file=sys.stderr)
        return 2

    Path(root + ".scalar.dat").write_text(
        series(fixture, OFFSET * index, skip), encoding="utf-8"
    )
    print(f"qmcpack stub: section {index} wrote {root}.scalar.dat")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
