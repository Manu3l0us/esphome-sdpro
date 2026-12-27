"""GeekMagic dashboards on an ESP8266 SD Pro clock, without flash writes.

Emulates the small part of the SmallTV Ultra HTTP API that geekmagic-hacs uses.
Each JPEG is held in RAM while it is drawn on the ST7789 panel, or decoded straight
from the TCP stream when memory is short. It is never written to flash.
"""

from esphome import pins
import esphome.codegen as cg
from esphome.components import light, spi
import esphome.config_validation as cv
from esphome.const import (
    CONF_COLOR_ORDER,
    CONF_DC_PIN,
    CONF_ID,
    CONF_INVERT_COLORS,
    CONF_LIGHT_ID,
    CONF_PORT,
    CONF_RESET_PIN,
)

CONF_GAMMA = "gamma"
CONF_SATURATION = "saturation"

DEPENDENCIES = ["spi", "wifi", "light"]

ns = cg.esphome_ns.namespace("geekmagic_frame")
GeekMagicFrame = ns.class_("GeekMagicFrame", cg.Component, spi.SPIDevice)

CONFIG_SCHEMA = cv.All(
    cv.Schema(
        {
            cv.GenerateID(): cv.declare_id(GeekMagicFrame),
            cv.Required(CONF_DC_PIN): pins.gpio_output_pin_schema,
            cv.Required(CONF_RESET_PIN): pins.gpio_output_pin_schema,
            cv.Required(CONF_LIGHT_ID): cv.use_id(light.LightState),
            cv.Optional(CONF_PORT, default=80): cv.port,
            # As SmartClock-OSS drives this panel: MADCTL 0x08 (BGR) with inversion on.
            cv.Optional(CONF_COLOR_ORDER, default="bgr"): cv.one_of(
                "rgb", "bgr", lower=True
            ),
            cv.Optional(CONF_INVERT_COLORS, default=True): cv.boolean,
            # Corrections for a pale panel: above 1 for darker midtones and stronger colors
            cv.Optional(CONF_GAMMA, default=1.0): cv.float_range(min=0.5, max=3.0),
            cv.Optional(CONF_SATURATION, default=1.0): cv.float_range(min=0.0, max=3.0),
        }
    )
    .extend(cv.COMPONENT_SCHEMA)
    # Some ST7789 panels do not work in MODE0; TFT_eSPI drives them in MODE3.
    .extend(spi.spi_device_schema(True, default_data_rate=40e6, default_mode="MODE3")),
    cv.only_on_esp8266,
)


async def to_code(config):
    var = cg.new_Pvariable(config[CONF_ID], config[CONF_PORT])
    await cg.register_component(var, config)
    await spi.register_spi_device(var, config, write_only=True)
    cg.add(var.set_dc_pin(await cg.gpio_pin_expression(config[CONF_DC_PIN])))
    cg.add(var.set_reset_pin(await cg.gpio_pin_expression(config[CONF_RESET_PIN])))
    cg.add(var.set_light(await cg.get_variable(config[CONF_LIGHT_ID])))
    cg.add(var.set_bgr(config[CONF_COLOR_ORDER] == "bgr"))
    cg.add(var.set_invert(config[CONF_INVERT_COLORS]))
    cg.add(var.set_image_tuning(config[CONF_GAMMA], config[CONF_SATURATION]))
