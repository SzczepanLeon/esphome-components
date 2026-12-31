import re
from collections import namedtuple
from pathlib import Path

import esphome.config_validation as cv
from esphome.const import CONF_ID
from esphome import codegen as cg

CODEOWNERS = ["@SzczepanLeon", "@kubasaw"]
CONF_DRIVERS = "drivers"

wmbus_common_ns = cg.esphome_ns.namespace("wmbus_common")
WMBusCommon = wmbus_common_ns.class_("WMBusCommon", cg.Component)

# Core C++ driver files (driver_dynamic.cpp is part of the XMQ runtime, not a driver itself).
_NON_DRIVER_FILES = {"driver_dynamic.cpp"}

# createMeter() looks a configured type up by the name the driver registers under
# (setName/addNameAlias for C++ drivers, or name/aliases in generated_database.cpp
# for builtin XMQ drivers). Read those names at config-validation time so that
# unknown driver types are rejected before building.
_DRIVER_NAME_RE = re.compile(r'\.(setName|addNameAlias)\s*\(\s*"([^"]+)"\s*\)')
_XMQ_BUILTIN_RE = re.compile(
    r'^\s*\{\s*"([^"]+)"\s*,\s*"([^"]*)"\s*,\s*("(?:[^"\\]|\\.)*")\s*,\s*false\s*\},?\s*$'
)
_XMQ_MVT_RE = re.compile(r'^\s*\{\s*\{\s*([^}]+)\}\s*,\s*"([^"]+)"\s*\},?\s*$')

Driver = namedtuple("Driver", "name kind source aliases content_literal mvts")


def _registered_cpp_names(source):
    """Names a C++ driver_<x>.cpp registers itself under, as (name, aliases)."""
    names = {"setName": set(), "addNameAlias": set()}
    for call, name in _DRIVER_NAME_RE.findall(source.read_text(encoding="utf-8")):
        names[call].add(name)

    # Not a user error - the driver cannot be selected at all if we get here.
    if len(names["setName"]) != 1:
        raise ValueError(
            f"{source.name} must call di.setName() with exactly one name, "
            f"found {sorted(names['setName']) or 'none'}"
        )

    return names["setName"].pop(), tuple(sorted(names["addNameAlias"]))


def _collect_xmq_drivers(db_path):
    """Parse builtin XMQ drivers and their MVT detection entries from generated_database.cpp."""
    text = db_path.read_text(encoding="utf-8")
    b_start = text.index("builtins_[] =")
    m_start = text.index("builtins_mvts_[] =")
    b_block = text[b_start:m_start]
    m_block = text[m_start:]

    mvts_by_name = {}
    for line in m_block.splitlines():
        m = _XMQ_MVT_RE.match(line)
        if m:
            mvts_by_name.setdefault(m.group(2), []).append(m.group(1).strip())

    result = []
    for line in b_block.splitlines():
        m = _XMQ_BUILTIN_RE.match(line)
        if not m:
            continue
        name, aliases_str, content_literal = m.group(1), m.group(2), m.group(3)
        aliases = tuple(a.strip() for a in aliases_str.split(",") if a.strip())
        result.append(
            Driver(
                name=name,
                kind="xmq",
                source=None,
                aliases=aliases,
                content_literal=content_literal,
                mvts=tuple(mvts_by_name.get(name, ())),
            )
        )
    return result


def _collect_drivers():
    """Every name accepted in the config, mapped to the driver providing it."""
    base = Path(__file__).parent
    drivers = {}

    for source in sorted(base.glob("driver_*.cpp")):
        if source.name in _NON_DRIVER_FILES:
            continue
        name, aliases = _registered_cpp_names(source)
        driver = Driver(
            name=name,
            kind="cpp",
            source=source,
            aliases=aliases,
            content_literal=None,
            mvts=(),
        )
        for alias in (name, *aliases):
            if alias in drivers:
                raise ValueError(
                    f"{source.name} and {drivers[alias].name} both "
                    f'register the driver name "{alias}"'
                )
            drivers[alias] = driver

    db_path = base / "generated_database.cpp"
    for driver in _collect_xmq_drivers(db_path):
        for alias in (driver.name, *driver.aliases):
            if alias in drivers:
                raise ValueError(
                    f"{driver.name} and {drivers[alias].name} both "
                    f'register the driver name "{alias}"'
                )
            drivers[alias] = driver

    return drivers


DRIVERS = _collect_drivers()

# Names usable as a meter type, aliases included.
AVAILABLE_DRIVERS = set(DRIVERS)
# Canonical names only, so that "drivers: all" does not list a driver twice.
DRIVER_NAMES = {driver.name for driver in DRIVERS.values()}

_registered_drivers = set()


validate_driver = cv.All(
    cv.one_of(*AVAILABLE_DRIVERS, lower=True, space="_"),
    lambda driver: _registered_drivers.add(driver) or driver,
)


CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(): cv.declare_id(WMBusCommon),
        cv.Optional(CONF_DRIVERS, default=set()): cv.All(
            lambda x: DRIVER_NAMES if x == "all" else set(x) if isinstance(x, list) else x,
            {validate_driver},
        ),
    }
)


def _selected_drivers():
    """Drivers the configuration selected, deduplicated across aliases."""
    return {DRIVERS[name] for name in _registered_drivers}


def FILTER_SOURCE_FILES():
    """Return set of source files to exclude from ESPHome compilation."""
    selected = _selected_drivers()
    kept_cpp = {d.source.name for d in selected if d.kind == "cpp"}
    all_cpp = {d.source.name for d in DRIVERS.values() if d.kind == "cpp"}
    # Always exclude the full generated_database.cpp; to_code() emits only selected XMQ drivers.
    return (all_cpp - kept_cpp) | {"generated_database.cpp"}


def _keep_symbol(driver):
    """Symbol defined by KEEP_DRIVER() in driver_<name>.cpp."""
    stem = driver.source.stem.removeprefix("driver_").replace("-", "_")
    return f"wmbus_driver_{stem}_linked"


def _c_escape(s):
    return s.replace("\\", "\\\\").replace('"', '\\"')


async def to_code(config):
    drivers = sorted(_selected_drivers(), key=lambda d: d.name)
    var = cg.new_Pvariable(config[CONF_ID], [driver.name for driver in drivers])
    await cg.register_component(var, config)

    cpp_drivers = [d for d in drivers if d.kind == "cpp"]
    xmq_drivers = [d for d in drivers if d.kind == "xmq"]

    # Reference each selected C++ driver's KEEP_DRIVER symbol from main.cpp so the
    # linker keeps its object file; see KEEP_DRIVER in meters.h.
    if cpp_drivers:
        symbols = [_keep_symbol(driver) for driver in cpp_drivers]
        for symbol in symbols:
            cg.add_global(cg.RawStatement(f"extern bool {symbol};"))
        refs = ", ".join(f"&{symbol}" for symbol in symbols)
        cg.add_global(
            cg.RawStatement(
                f"static bool *const wmbus_kept_drivers[] __attribute__((used)) = {{{refs}}};"
            )
        )

    # Emit only the selected builtin XMQ drivers and their MVT entries into main.cpp
    # (generated_database.cpp is excluded via FILTER_SOURCE_FILES to save flash).
    if xmq_drivers:
        builtin_lines = [
            f'  {{ "{_c_escape(d.name)}", "{_c_escape(",".join(d.aliases))}", {d.content_literal}, false }},'
            for d in xmq_drivers
        ]
        cg.add_global(
            cg.RawStatement(
                "static BuiltinDriver esphome_wmbus_builtins[] = {\n"
                + "\n".join(builtin_lines)
                + "\n};\n"
                "BuiltinDriver *wmbus_builtins_ptr = esphome_wmbus_builtins;\n"
                f"size_t wmbus_builtins_count = {len(xmq_drivers)};"
            )
        )
    else:
        cg.add_global(
            cg.RawStatement(
                "BuiltinDriver *wmbus_builtins_ptr = nullptr;\n"
                "size_t wmbus_builtins_count = 0;"
            )
        )

    mvt_lines = [
        f'  {{ {{ {mvt} }}, "{_c_escape(d.name)}" }},'
        for d in xmq_drivers
        for mvt in d.mvts
    ]
    if mvt_lines:
        cg.add_global(
            cg.RawStatement(
                "static const MapToDriver esphome_wmbus_builtins_mvts[] = {\n"
                + "\n".join(mvt_lines)
                + "\n};\n"
                "const MapToDriver *wmbus_builtins_mvts_ptr = esphome_wmbus_builtins_mvts;\n"
                f"size_t wmbus_builtins_mvts_count = {len(mvt_lines)};"
            )
        )
    else:
        cg.add_global(
            cg.RawStatement(
                "const MapToDriver *wmbus_builtins_mvts_ptr = nullptr;\n"
                "size_t wmbus_builtins_mvts_count = 0;"
            )
        )
