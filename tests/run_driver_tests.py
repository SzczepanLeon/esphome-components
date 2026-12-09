#!/usr/bin/env python3
"""Run the "// Test:" blocks found at the end of the wmbus_common drivers.

The drivers come from wmbusmeters together with their test telegrams:

    // Test: <name> <driver> <id> <key|NOKEY>
    // Comment: <optional text>
    // telegram=|<hex, DLL CRCs removed>|
    // {<expected json>}
    // |<expected default fields, ';'-separated>

wmbusmeters runs them with its own test suite; this repository did not run
them at all. This script feeds each telegram to tests/host/build/decode (the
real wmbus_common sources, built for the host) and compares the output:

  * JSON: same keys and values. "timestamp" is ignored (wmbusmeters fakes it
    in its tests), and the driver name may appear as "meter" (older
    wmbusmeters) or "driver". Numbers are compared with a small tolerance.
  * Fields line: every column except the trailing timestamp.

Wired M-Bus telegrams (long frames 68 L L 68 ...) are skipped: the ESPHome
components only receive wireless M-Bus, and the host decoder parses the
telegram as wM-Bus.

Usage: run_driver_tests.py --decoder tests/host/build/decode [driver ...]
"""
import argparse
import json
import math
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
DRIVERS = ROOT / "components" / "wmbus_common"

TEST_RE = re.compile(r"^//\s*Test:\s*(\S+)\s+(\S+)\s+(\S+)\s+(\S+)\s*$")
# timestamp is faked by wmbusmeters tests; device and rssi_dbm describe the
# receiver, which a simulated telegram does not have.
# "_" (always "telegram") is missing in tests from older wmbusmeters versions.
IGNORED_KEYS = {"timestamp", "device", "rssi_dbm", "_"}


def parse_tests(path):
    """Yield dicts with name, driver, id, key, telegram, json, fields, line."""
    lines = path.read_text(encoding="utf-8", errors="replace").splitlines()
    i = 0
    while i < len(lines):
        m = TEST_RE.match(lines[i].strip())
        if not m:
            i += 1
            continue
        test = dict(zip(("name", "driver", "id", "key"), m.groups()))
        test["file"], test["line"] = path.name, i + 1
        test["telegram"] = test["json"] = test["fields"] = None
        i += 1
        while i < len(lines) and lines[i].startswith("//") and not TEST_RE.match(lines[i].strip()):
            body = lines[i][2:].strip()
            if body.startswith("telegram="):
                test["telegram"] = body[len("telegram="):].strip("|")
            elif body.startswith("{"):
                # Some expected JSONs are wrapped over several comment lines.
                while not body.rstrip().endswith("}") and i + 1 < len(lines) \
                        and lines[i + 1].startswith("//") and not lines[i + 1][2:].strip().startswith("|"):
                    i += 1
                    body += " " + lines[i][2:].strip()
                test["json"] = body
            elif body.startswith("|"):
                test["fields"] = body[1:]
            i += 1
        yield test


def normalise(obj):
    obj = dict(obj)
    for k in IGNORED_KEYS:
        obj.pop(k, None)
    if "meter" in obj and "driver" not in obj:
        obj["driver"] = obj.pop("meter")
    return obj


def same_value(a, b):
    if isinstance(a, bool) or isinstance(b, bool):
        return a == b
    if isinstance(a, (int, float)) and isinstance(b, (int, float)):
        return math.isclose(a, b, rel_tol=1e-6, abs_tol=1e-6)
    return a == b


def compare_json(expected, actual):
    errors = []
    exp, act = normalise(expected), normalise(actual)
    for k in sorted(exp.keys() - act.keys()):
        errors.append(f"missing  {k} (expected {exp[k]!r})")
    for k in sorted(act.keys() - exp.keys()):
        errors.append(f"extra    {k} = {act[k]!r}")
    for k in sorted(exp.keys() & act.keys()):
        if not same_value(exp[k], act[k]):
            errors.append(f"differs  {k}: expected {exp[k]!r}, got {act[k]!r}")
    return errors


def compare_fields(expected, actual):
    exp, act = expected.split(";")[:-1], actual.split(";")[:-1]  # drop timestamp
    if len(exp) != len(act):
        return [f"fields   expected {expected!r}, got {actual!r}"]
    for e, a in zip(exp, act):
        try:
            if same_value(float(e), float(a)):
                continue
        except ValueError:
            pass
        if e != a:
            return [f"fields   expected {expected!r}, got {actual!r}"]
    return []


def is_wired_mbus(telegram):
    t = telegram.replace("_", "").lower()
    return len(t) >= 8 and t[0:2] == "68" and t[6:8] == "68" and t[2:4] == t[4:6]


def run(decoder, test):
    key = test["key"]
    proc = subprocess.run(
        [decoder, test["driver"], test["id"], key, test["telegram"], test["name"]],
        capture_output=True, text=True, timeout=30,
    )
    if proc.returncode != 0:
        return [f"decoder exit {proc.returncode}: {proc.stderr.strip()}"]
    out = proc.stdout.splitlines()
    errors = []
    if test["json"]:
        try:
            errors += compare_json(json.loads(test["json"]), json.loads(out[0]))
        except (json.JSONDecodeError, IndexError) as e:
            errors.append(f"bad json: {e}: {out[:1]}")
    if test["fields"] is not None and len(out) > 1:
        errors += compare_fields(test["fields"], out[1])
    return errors


def run_text_field_checks(decoder, only_drivers):
    """Check tests/text_fields.txt: text values as the text sensor reads them."""
    path = ROOT / "tests" / "text_fields.txt"
    if not path.exists():
        return 0, []
    tests = {}
    for f in DRIVERS.glob("driver_*.cpp"):
        for t in parse_tests(f):
            tests[(f.stem[len("driver_"):], t["name"])] = t
    passed, failures = 0, []
    for n, line in enumerate(path.read_text().splitlines(), 1):
        if not line.strip() or line.startswith("#"):
            continue
        drv, name, field, expected = line.split(None, 3)
        if only_drivers and drv not in only_drivers:
            continue
        where = f"text_fields.txt:{n} {name} {field}"
        t = tests.get((drv, name))
        if t is None:
            failures.append((where, [f"no test {name} in driver_{drv}.cpp"]))
            continue
        proc = subprocess.run(
            [decoder, t["driver"], t["id"], t["key"], t["telegram"], t["name"], field],
            capture_output=True, text=True, timeout=30,
        )
        got = None
        for out in proc.stdout.splitlines():
            if out.startswith(field + "="):
                got = out[len(field) + 1:]
        if proc.returncode == 0 and got == expected.strip():
            passed += 1
        else:
            failures.append((where, [f"expected {expected.strip()!r}, got {got!r} {proc.stderr.strip()}"]))
    return passed, failures


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--decoder", required=True)
    ap.add_argument("--strict", action="store_true",
                    help="fail on any driver; default: only on drivers given or listed in tests/checked_drivers.txt")
    ap.add_argument("drivers", nargs="*", help="only these driver files, e.g. hydrus")
    args = ap.parse_args()

    checked_file = ROOT / "tests" / "checked_drivers.txt"
    checked = set()
    if checked_file.exists():
        checked = {l.strip() for l in checked_file.read_text().splitlines() if l.strip() and not l.startswith("#")}

    files = sorted(DRIVERS.glob("driver_*.cpp"))
    if args.drivers:
        files = [f for f in files if f.stem[len("driver_"):] in args.drivers]

    passed = failed = known = skipped = 0
    failures = []
    for f in files:
        drv = f.stem[len("driver_"):]
        must_pass = args.strict or bool(args.drivers) or drv in checked
        for t in parse_tests(f):
            if not t["telegram"]:
                continue
            if is_wired_mbus(t["telegram"]):
                skipped += 1
                continue
            errors = run(args.decoder, t)
            where = f"{t['file']}:{t['line']} {t['name']}"
            if not errors:
                passed += 1
            elif must_pass:
                failed += 1
                failures.append((where, errors))
            else:
                known += 1
                print(f"known    {where}: {errors[0]}")

    tp, tf = run_text_field_checks(args.decoder, set(args.drivers))
    passed += tp
    failed += len(tf)
    failures += tf

    for where, errors in failures:
        print(f"FAIL     {where}")
        for e in errors:
            print(f"         {e}")
    print(f"\n{passed} passed, {failed} failed, {known} failing in unchecked drivers, "
          f"{skipped} wired M-Bus skipped")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
