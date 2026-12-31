#!/usr/bin/env python3
"""Run the wmbusmeters driver tests for both C++ and builtin XMQ drivers.

Test cases come from two places:
  1. "// Test:" comment blocks in the remaining C++ drivers
     (components/wmbus_common/driver_*.cpp).
  2. tests/driver_tests.json, extracted from upstream wmbusmeters
     drivers/src/*.xmq for the builtin XMQ drivers.

This script feeds each telegram to tests/host/build/decode (the real
wmbus_common sources, built for the host) and compares the output:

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
import os
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
DRIVERS = ROOT / "components" / "wmbus_common"
XMQ_TESTS = ROOT / "tests" / "driver_tests.json"

TEST_RE = re.compile(r"^//\s*Test:\s*(\S+)\s+(\S+)\s+(\S+)\s+(\S+)\s*$")
# timestamp is faked by wmbusmeters tests; device and rssi_dbm describe the
# receiver, which a simulated telegram does not have.
# "_" (always "telegram") is missing in tests from older wmbusmeters versions.
IGNORED_KEYS = {"timestamp", "device", "rssi_dbm", "_"}
# Drivers whose upstream XMQ formulas add raw seconds/hours to '2000-01-01 00:00:00'
# across DST boundaries. Upstream runs all driver tests with TZ=UTC (drivers/test_case.sh),
# and ESPHome's newlib mktime() always operates in UTC (verified by decode_esphome_tz).
UTC_ONLY_DRIVERS = {"apatorna1", "rfmtx1"}


def parse_cpp_tests(path):
    """Yield dicts with name, driver, id, key, telegram, json, fields, where."""
    lines = path.read_text(encoding="utf-8", errors="replace").splitlines()
    i = 0
    while i < len(lines):
        m = TEST_RE.match(lines[i].strip())
        if not m:
            i += 1
            continue
        test = dict(zip(("name", "driver", "id", "key"), m.groups()))
        test["where"] = f"{path.name}:{i + 1} {test['name']}"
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


def load_all_tests():
    """Return ordered dict {driver_key: [test_dict, ...]} for C++ and XMQ drivers."""
    by_driver = {}

    for f in sorted(DRIVERS.glob("driver_*.cpp")):
        drv = f.stem[len("driver_"):]
        tests = list(parse_cpp_tests(f))
        if tests:
            by_driver[drv] = tests

    if XMQ_TESTS.exists():
        data = json.loads(XMQ_TESTS.read_text(encoding="utf-8"))
        for drv, tests in sorted(data.items()):
            entries = []
            for idx, t in enumerate(tests, 1):
                entry = dict(t)
                entry.setdefault("json", None)
                entry.setdefault("fields", None)
                entry["where"] = f"{drv}.xmq#{idx} {t['name']}"
                entries.append(entry)
            by_driver[drv] = entries

    return by_driver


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
        if k == "name" and exp[k] == "":
            continue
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


def run(decoder, test, drv=None):
    key = test["key"]
    env = None
    if drv in UTC_ONLY_DRIVERS or test["driver"] in UTC_ONLY_DRIVERS:
        env = dict(os.environ, TZ="UTC")
    proc = subprocess.run(
        [decoder, test["driver"], test["id"], key, test["telegram"], test["name"]],
        capture_output=True, text=True, timeout=30, env=env,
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


def run_text_field_checks(decoder, all_tests, only_drivers):
    """Check tests/text_fields.txt: text values as the text sensor reads them."""
    path = ROOT / "tests" / "text_fields.txt"
    if not path.exists():
        return 0, []
    tests = {}
    for drv, drv_tests in all_tests.items():
        for t in drv_tests:
            tests[(drv, t["name"])] = t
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
            failures.append((where, [f"no test {name} in driver {drv}"]))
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
    ap.add_argument("drivers", nargs="*", help="only these drivers, e.g. hydrus")
    args = ap.parse_args()

    checked_file = ROOT / "tests" / "checked_drivers.txt"
    checked = set()
    if checked_file.exists():
        checked = {l.strip() for l in checked_file.read_text().splitlines() if l.strip() and not l.startswith("#")}

    all_tests = load_all_tests()
    if args.drivers:
        selected = {drv: all_tests[drv] for drv in args.drivers if drv in all_tests}
    else:
        selected = all_tests

    passed = failed = known = skipped = 0
    failures = []
    for drv, drv_tests in sorted(selected.items()):
        must_pass = args.strict or bool(args.drivers) or drv in checked
        for t in drv_tests:
            if not t["telegram"]:
                continue
            if is_wired_mbus(t["telegram"]):
                skipped += 1
                continue
            errors = run(args.decoder, t, drv)
            where = t["where"]
            if not errors:
                passed += 1
            elif must_pass:
                failed += 1
                failures.append((where, errors))
            else:
                known += 1
                print(f"known    {where}: {errors[0]}")

    tp, tf = run_text_field_checks(args.decoder, all_tests, set(args.drivers))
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
