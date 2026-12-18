import esphome.codegen as cg
from esphome.components import i2c, text_sensor
import esphome.config_validation as cv
from esphome.types import ConfigType

DEPENDENCIES = ["i2c"]

tplink_hs220_ns = cg.esphome_ns.namespace("tplink_hs220")
TPLinkHS220VersionTextSensor = tplink_hs220_ns.class_(
    "TPLinkHS220VersionTextSensor", text_sensor.TextSensor, cg.Component, i2c.I2CDevice
)

CONFIG_SCHEMA = (
    text_sensor.text_sensor_schema(TPLinkHS220VersionTextSensor)
    .extend(cv.COMPONENT_SCHEMA)
    .extend(i2c.i2c_device_schema(0x10))
)


async def to_code(config: ConfigType) -> None:
    var = await text_sensor.new_text_sensor(config)
    await cg.register_component(var, config)
    await i2c.register_i2c_device(var, config)
