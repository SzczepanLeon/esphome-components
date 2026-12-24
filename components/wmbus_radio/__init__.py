from contextlib import suppress
import esphome.codegen as cg
import esphome.config_validation as cv
from esphome import pins, automation
from esphome.components import spi
from esphome.cpp_generator import LambdaExpression
from esphome.const import (
    CONF_ID,
    CONF_RESET_PIN,
    CONF_IRQ_PIN,
    CONF_TRIGGER_ID,
    CONF_FORMAT,
    CONF_DATA,
)
from pathlib import Path

CODEOWNERS = ["@SzczepanLeon", "@kubasaw"]

DEPENDENCIES = ["esp32", "spi"]

AUTO_LOAD = ["wmbus_common"]

MULTI_CONF = True

CONF_RADIO_ID = "radio_id"
CONF_ON_FRAME = "on_frame"
CONF_RADIO_TYPE = "radio_type"
CONF_MARK_AS_HANDLED = "mark_as_handled"
CONF_BUSY_PIN = "busy_pin"
CONF_FREQUENCY = "frequency"
CONF_RX_GAIN = "rx_gain"
CONF_RF_SWITCH = "rf_switch"
CONF_SYNC_MODE = "sync_mode"
CONF_HAS_TCXO = "has_tcxo"
CONF_CC1101_REGISTERS = "cc1101_registers"

# Registers the CC1101 driver depends on: GDO/FIFO setup, sync word, packet
# handling (IOCFG2..PKTCTRL0) and the frequency word (set with `frequency`).
CC1101_PROTECTED_REGISTERS = set(range(0x00, 0x09)) | {0x0D, 0x0E, 0x0F}


def _validate_cc1101_register_map(value):
    for address in value:
        if address > 0x2E:
            raise cv.Invalid(
                f"0x{address:02X} is not a CC1101 configuration register (0x00-0x2E)")
        if address in CC1101_PROTECTED_REGISTERS:
            raise cv.Invalid(
                f"Register 0x{address:02X} is set by the driver and cannot be overridden")
    return value


def _validate_cc1101_registers(config):
    if CONF_CC1101_REGISTERS in config and config[CONF_RADIO_TYPE] != "CC1101":
        raise cv.Invalid(
            f"'{CONF_CC1101_REGISTERS}' can only be used with radio_type: CC1101")
    return config

radio_ns = cg.esphome_ns.namespace("wmbus_radio")
RadioComponent = radio_ns.class_("Radio", cg.Component)
RadioTransceiver = radio_ns.class_(
    "RadioTransceiver", spi.SPIDevice, cg.Component)
Frame = radio_ns.class_("Frame")
FrameOutputFormat = Frame.enum("OutputFormat")
FramePtr = Frame.operator("ptr")
FrameTrigger = radio_ns.class_(
    "FrameTrigger", automation.Trigger.template(FramePtr))

TRANSCEIVER_NAMES = {
    r.stem.removeprefix("transceiver_").upper()
    for r in Path(__file__).parent.glob("transceiver_*.cpp")
    if r.is_file()
}

_selected_radio_types = set()


def _validate_radio_type(value):
    value = cv.one_of(*TRANSCEIVER_NAMES, upper=True)(value)
    _selected_radio_types.add(value)
    return value

RX_GAIN_OPTIONS = {
    "BOOSTED": "RX_GAIN_BOOSTED",
    "POWER_SAVING": "RX_GAIN_POWER_SAVING",
}

SYNC_MODE_OPTIONS = {
    "NORMAL": "SYNC_MODE_NORMAL",
    "ULTRA_LOW_LATENCY": "SYNC_MODE_ULTRA_LOW_LATENCY",
}

def FILTER_SOURCE_FILES():
    """Return set of transceiver source files to exclude from compilation."""
    exclude = set()
    for name in TRANSCEIVER_NAMES - _selected_radio_types:
        lower = name.lower()
        exclude.add(f"transceiver_{lower}.cpp")
        exclude.add(f"transceiver_{lower}.h")
    return exclude


CONFIG_SCHEMA = cv.All(
    cv.Schema(
        {
            cv.GenerateID(): cv.declare_id(RadioComponent),
            cv.GenerateID(CONF_RADIO_ID): cv.declare_id(RadioTransceiver),
            cv.Required(CONF_RADIO_TYPE): _validate_radio_type,
            # Changed to gpio_output_pin_schema to support I/O expanders
            cv.Optional(CONF_RESET_PIN): pins.gpio_output_pin_schema,
            cv.Required(CONF_IRQ_PIN): pins.internal_gpio_input_pin_schema,
            # Optional BUSY pin for SX1262
            cv.Optional(CONF_BUSY_PIN): pins.gpio_input_pin_schema,
            # Operating frequency (CC1101 only). Range: 300–928 MHz. Default: 868.95 MHz
            cv.Optional(CONF_FREQUENCY, default="868.95MHz"): cv.All(
                cv.frequency,
                cv.Range(min=300e6, max=928e6),
            ),
            # Optional RX gain mode for SX1262 (default: BOOSTED for better sensitivity)
            cv.Optional(CONF_RX_GAIN, default="BOOSTED"): cv.one_of(
                *RX_GAIN_OPTIONS, upper=True
            ),
            # Use DIO2 as RF switch control (SX1262 only, default: False)
            cv.Optional(CONF_RF_SWITCH, default=False): cv.boolean,
            # Sync mode for packet detection (SX1262 only, default: NORMAL)
            cv.Optional(CONF_SYNC_MODE, default="NORMAL"): cv.one_of(
                *SYNC_MODE_OPTIONS, upper=True
            ),
            # Use DIO3 to drive an external TCXO (SX1262 only, default: True)
            cv.Optional(CONF_HAS_TCXO, default=True): cv.boolean,
            # CC1101 only: raw register values written over the driver defaults
            cv.Optional(CONF_CC1101_REGISTERS): cv.All(
                cv.Schema({cv.hex_uint8_t: cv.hex_uint8_t}),
                _validate_cc1101_register_map,
            ),
            cv.Optional(CONF_ON_FRAME): automation.validate_automation(
                {
                    cv.GenerateID(CONF_TRIGGER_ID): cv.declare_id(FrameTrigger),
                    cv.Optional(CONF_MARK_AS_HANDLED, default=False): cv.boolean,
                }
            ),
        }
    )
    .extend(spi.spi_device_schema(default_data_rate=1e6, default_mode="MODE0"))
    .extend(cv.COMPONENT_SCHEMA),
    _validate_cc1101_registers,
)


async def to_code(config):
    cg.add(cg.LineComment("WMBus RadioTransceiver"))

    config[CONF_RADIO_ID].type = radio_ns.class_(
        config[CONF_RADIO_TYPE], RadioTransceiver
    )
    radio_var = cg.new_Pvariable(config[CONF_RADIO_ID])

    if CONF_RESET_PIN in config:
        reset_pin = await cg.gpio_pin_expression(config[CONF_RESET_PIN])
        cg.add(radio_var.set_reset_pin(reset_pin))

    irq_pin = await cg.gpio_pin_expression(config[CONF_IRQ_PIN])
    cg.add(radio_var.set_irq_pin(irq_pin))

    # Optional BUSY pin for SX1262
    if CONF_BUSY_PIN in config:
        busy_pin = await cg.gpio_pin_expression(config[CONF_BUSY_PIN])
        cg.add(radio_var.set_busy_pin(busy_pin))

    # Operating frequency
    cg.add(radio_var.set_frequency_hz(int(config[CONF_FREQUENCY])))

    # RX gain mode
    cg.add(radio_var.set_rx_gain_mode(RX_GAIN_OPTIONS[config[CONF_RX_GAIN]]))

    # RF switch (DIO2 control)
    cg.add(radio_var.set_rf_switch(config[CONF_RF_SWITCH]))

    # Sync mode
    cg.add(radio_var.set_sync_mode(SYNC_MODE_OPTIONS[config[CONF_SYNC_MODE]]))

    # TCXO via DIO3
    cg.add(radio_var.set_tcxo(config[CONF_HAS_TCXO]))

    # CC1101 register overrides
    for address, value in config.get(CONF_CC1101_REGISTERS, {}).items():
        cg.add(radio_var.add_register_override(address, value))

    await spi.register_spi_device(radio_var, config)
    await cg.register_component(radio_var, config)

    cg.add(cg.LineComment("WMBus Component"))
    var = cg.new_Pvariable(config[CONF_ID])
    cg.add(var.set_radio(radio_var))

    await cg.register_component(var, config)

    for conf in config.get(CONF_ON_FRAME, []):
        trig = cg.new_Pvariable(
            conf[CONF_TRIGGER_ID], var, conf[CONF_MARK_AS_HANDLED])
        await automation.build_automation(
            trig,
            [(FramePtr, "frame")],
            conf,
        )


with suppress(ImportError):
    from ..socket_transmitter import (
        SOCKET_SEND_ACTION_SCHEMA,
        SocketTransmitterSendAction,
    )

    FRAME_SOCKET_SEND_SCHEMA = SOCKET_SEND_ACTION_SCHEMA.extend(
        {
            cv.Required(CONF_FORMAT): cv.one_of(
                "hex",
                "raw",
                "rtlwmbus",
                lower=True,
            ),
            cv.Optional(CONF_DATA): cv.invalid(
                "If you want to specify data to be sent, use generic 'socket_transmitter.send' action"
            ),
        }
    )

    @automation.register_action(
        "wmbus_radio.send_frame_with_socket",
        SocketTransmitterSendAction,
        FRAME_SOCKET_SEND_SCHEMA,
    )
    async def send_frame_with_socket_to_code(config, action_id, template_arg, args):
        output_type = {
            "hex": cg.std_string,
            "raw": cg.std_vector.template(cg.uint8),
            "rtlwmbus": cg.std_string,
        }[config[CONF_FORMAT]]

        paren = await cg.get_variable(config[CONF_ID])
        var = cg.new_Pvariable(
            action_id, cg.TemplateArguments(output_type, *template_arg), paren
        )
        template_ = LambdaExpression(
            f"return frame->as_{config[CONF_FORMAT]}();", args, ""
        )

        cg.add(var.set_data(template_))

        return var
