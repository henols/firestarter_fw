#!/usr/bin/env python3
"""scripts/ds_shared_groups.py -- the groups of the shared operation tests.

Reads the trace file of a DS_TRACE build (test/native/avr/_shared/ds_trace.h)
and finds, for each suite and part operation, the parts that made the same
bus cycles and have the same share key (test/native/avr/_shared/ds_shared.h)
on each shield. Each test runs once on each shield (_shared/ds_shields.h), so
a part operation has one trace line for each shield.
Each such group of two or more parts becomes one shared test: the first part
in the part table is the lead, and the others are members.

Pin-map tests put nothing on the bus, and each chip ID test has the bytes of
its part, so the script leaves out each operation whose name has "pin_map" or
"chip_id".

Make the trace file (a DS_TRACE build runs every part operation, also the
members of a group):

    PLATFORMIO_BUILD_FLAGS=-DDS_TRACE=1 DS_TRACE_OUT=/tmp/trace.txt \\
        pio test -e native_ds_strict -f '*test_ds_eprom' ...

Usage:
    python3 scripts/ds_shared_groups.py TRACE            # print the tables
    python3 scripts/ds_shared_groups.py TRACE --check    # compare with the suites

The tables are C++ for the `kShared` list of each suite. With --check, the
script reads the `kShared` list of each suite file and prints each difference.
Exit status: 0 when the lists agree with the trace (or without --check), 1
when one differs, 2 when the trace file has no part operation.
"""

import argparse
import re
import sys
from collections import OrderedDict
from pathlib import Path

SUITE_PARENT = Path("test") / "native" / "avr"
SKIPPED_OPS = ("pin_map", "chip_id")
ENTRY = re.compile(r'\{\s*"(\w+)"\s*,\s*"(\w+)"\s*,\s*\{([^{}]*)\}\s*\}')


SHIELD_SUFFIXES = ("_rev22", "_rev01")


def shield_of(test):
    """The shield suffix of a test name ("" when it has none)."""
    for suffix in SHIELD_SUFFIXES:
        if test.endswith(suffix):
            return suffix
    return ""


def read_trace(path):
    """Returns {suite: {op: [(part, run)]}} in trace order. run is the tuple
    of (shield, key, hash) of each shield, sorted by shield."""
    suites = OrderedDict()
    for line in Path(path).read_text().splitlines():
        fields = line.split("|")
        if len(fields) != 8:
            continue
        suite, test, part, op, key, trace, _failed, _ignored = fields
        if not part or any(s in op for s in SKIPPED_OPS):
            continue
        ops = suites.setdefault(suite, OrderedDict())
        runs = ops.setdefault(op, OrderedDict())
        runs.setdefault(part, {})[shield_of(test)] = (key, trace)
    for ops in suites.values():
        for op, runs in ops.items():
            ops[op] = [(part, tuple(sorted((s,) + v for s, v in by_shield.items())))
                       for part, by_shield in runs.items()]
    return suites


def groups_of(suites):
    """Returns {suite: [(op, lead, [members])]}."""
    out = OrderedDict()
    for suite, ops in suites.items():
        groups = []
        for op, runs in ops.items():
            by_run = OrderedDict()
            for part, run in runs:
                by_run.setdefault(run, []).append(part)
            for parts in by_run.values():
                if len(parts) > 1:
                    groups.append((op, parts[0], parts[1:]))
        out[suite] = groups
    return out


def cpp_table(groups):
    lines = ["static const std::vector<ds::SharedGroup> kShared = {"]
    for op, lead, members in groups:
        names = ", ".join('"%s"' % m for m in members)
        lines.append('    {"%s", "%s", {%s}},' % (op, lead, names))
    lines.append("};")
    return "\n".join(lines)


def read_suite_list(root, suite):
    """The kShared entries of the suite file, or None when it has none."""
    path = root / SUITE_PARENT / suite / (suite + ".cpp")
    if not path.exists():
        return None
    text = path.read_text()
    start = text.find("kShared = {")
    if start < 0:
        return None
    end = text.find("\n};", start)
    entries = []
    for op, lead, members in ENTRY.findall(text[start:end]):
        entries.append((op, lead, re.findall(r'"(\w+)"', members)))
    return entries


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("trace")
    ap.add_argument("--check", action="store_true")
    ap.add_argument("--root", default=str(Path(__file__).resolve().parent.parent))
    args = ap.parse_args(argv)

    suites = read_trace(args.trace)
    if not suites:
        print("ERROR: the trace file has no part operation (build with -DDS_TRACE=1)")
        return 2
    found = groups_of(suites)
    status = 0
    for suite, groups in found.items():
        tests = sum(len(runs) for runs in suites[suite].values())
        shared = sum(len(m) for _, _, m in groups)
        print("/* %s: %d part operation tests, %d groups, %d tests shared */" % (suite, tests, len(groups), shared))
        if not args.check:
            print(cpp_table(groups))
            continue
        listed = read_suite_list(Path(args.root), suite) or []
        want = {(op, lead, tuple(m)) for op, lead, m in groups}
        have = {(op, lead, tuple(m)) for op, lead, m in listed}
        for op, lead, m in sorted(want - have):
            print("  trace has, %s lists not: %s %s %s" % (suite, op, lead, ", ".join(m)))
            status = 1
        for op, lead, m in sorted(have - want):
            print("  %s lists, trace has not: %s %s %s" % (suite, op, lead, ", ".join(m)))
            status = 1
    return status


if __name__ == "__main__":
    sys.exit(main())
