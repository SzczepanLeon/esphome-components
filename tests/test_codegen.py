#!/usr/bin/env python3
"""Verify wmbus_common/__init__.py and units.py without requiring ESPHome installed."""
import asyncio
import importlib.util
import sys
import types
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
COMMON = ROOT / "components" / "wmbus_common"


def main():
    # 1. Verify units.py parses units.h
    spec_u = importlib.util.spec_from_file_location("wmbus_units", COMMON / "units.py")
    units_mod = importlib.util.module_from_spec(spec_u)
    spec_u.loader.exec_module(units_mod)
    assert units_mod.get_human_readable_unit("kwh") == "kWh"
    assert units_mod.get_human_readable_unit("m3") == "m³"
    assert units_mod.get_human_readable_unit("dbm") == "dBm"
    assert units_mod.get_human_readable_unit("ppm") == "ppm"

    # 2. Verify wmbus_common/__init__.py collects C++ + XMQ drivers, filters sources, and emits C++
    esphome_mod = types.ModuleType("esphome")
    cv_mod = types.ModuleType("esphome.config_validation")
    cg_mod = types.ModuleType("esphome.codegen")
    const_mod = types.ModuleType("esphome.const")
    const_mod.CONF_ID = "id"

    globals_emitted = []

    class FakeNS:
        def class_(self, name, *bases):
            return name

    cg_mod.esphome_ns = types.SimpleNamespace(namespace=lambda n: FakeNS())
    cg_mod.Component = object
    cg_mod.new_Pvariable = lambda i, *a: (i, a)

    async def _reg(v, c):
        pass

    cg_mod.register_component = _reg
    cg_mod.RawStatement = lambda s: s
    cg_mod.add_global = lambda s: globals_emitted.append(s)

    cv_mod.All = lambda *fns: (lambda v: v)
    cv_mod.one_of = lambda *vals, **kw: (lambda v: v)
    cv_mod.Schema = lambda d: d
    cv_mod.GenerateID = lambda: "id"
    cv_mod.declare_id = lambda c: c
    cv_mod.Optional = lambda k, **kw: k

    for name, mod in [
        ("esphome", esphome_mod),
        ("esphome.config_validation", cv_mod),
        ("esphome.codegen", cg_mod),
        ("esphome.const", const_mod),
    ]:
        sys.modules[name] = mod

    spec_i = importlib.util.spec_from_file_location("wmbus_common", COMMON / "__init__.py")
    wc = importlib.util.module_from_spec(spec_i)
    spec_i.loader.exec_module(wc)

    assert len(wc.DRIVER_NAMES) >= 150, f"expected >= 150 drivers, got {len(wc.DRIVER_NAMES)}"
    for required in ("hydrus", "multical21", "flowiq2200", "kamwater", "dme173", "izarv2", "izar", "auto", "unknown"):
        assert required in wc.AVAILABLE_DRIVERS, f"missing driver/alias {required}"

    # Selective build: 2 XMQ (including alias) + 1 C++
    wc._registered_drivers.clear()
    wc._registered_drivers.update(["hydrus", "multical21", "izar"])
    filtered = wc.FILTER_SOURCE_FILES()
    assert "generated_database.cpp" in filtered
    assert "driver_izar.cpp" not in filtered
    assert "driver_qwater.cpp" in filtered
    assert "driver_dynamic.cpp" not in filtered

    globals_emitted.clear()
    asyncio.run(wc.to_code({"id": "wmbus_common_id"}))
    code = "\n".join(globals_emitted)
    assert "wmbus_driver_izar_linked" in code
    assert '"hydrus"' in code
    assert '"kamwater"' in code
    assert '"abbb23"' not in code
    assert "wmbus_builtins_count = 2;" in code

    # Zero-driver build (e.g. wmbus_radio AUTO_LOAD without wmbus_meter)
    wc._registered_drivers.clear()
    assert "generated_database.cpp" in wc.FILTER_SOURCE_FILES()
    globals_emitted.clear()
    asyncio.run(wc.to_code({"id": "wmbus_common_id"}))
    code0 = "\n".join(globals_emitted)
    assert "wmbus_builtins_count = 0;" in code0
    assert "wmbus_builtins_mvts_count = 0;" in code0

    print(f"codegen OK: {len(wc.DRIVER_NAMES)} canonical drivers ({len(wc.AVAILABLE_DRIVERS)} with aliases)")


if __name__ == "__main__":
    main()
