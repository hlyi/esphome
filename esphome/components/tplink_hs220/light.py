import esphome.codegen as cg
from esphome.components import i2c, light
import esphome.config_validation as cv
from esphome.const import CONF_OUTPUT_ID
from esphome.types import ConfigType

DEPENDENCIES = ["i2c"]

tplink_hs220_ns = cg.esphome_ns.namespace("tplink_hs220")
TPLinkHS220Light = tplink_hs220_ns.class_(
    "TPLinkHS220Light", light.LightOutput, cg.Component, i2c.I2CDevice
)

CONFIG_SCHEMA = (
    light.BRIGHTNESS_ONLY_LIGHT_SCHEMA.extend(
        {
            cv.GenerateID(CONF_OUTPUT_ID): cv.declare_id(TPLinkHS220Light),
        }
    )
    .extend(cv.COMPONENT_SCHEMA)
    .extend(i2c.i2c_device_schema(0x10))
)


async def to_code(config: ConfigType) -> None:
    var = cg.new_Pvariable(config[CONF_OUTPUT_ID])
    await cg.register_component(var, config)
    await i2c.register_i2c_device(var, config)
    await light.register_light(var, config)
