import esphome.codegen as cg
from esphome.components import i2c, sensor
import esphome.config_validation as cv
from esphome.types import ConfigType

DEPENDENCIES = ["i2c"]

tplink_hs220_ns = cg.esphome_ns.namespace("tplink_hs220")
TPLinkHS220VoltageSensor = tplink_hs220_ns.class_(
    "TPLinkHS220VoltageSensor", sensor.Sensor, cg.PollingComponent, i2c.I2CDevice
)

CONFIG_SCHEMA = (
    sensor.sensor_schema(
        TPLinkHS220VoltageSensor, kind=sensor.VOLTAGE, accuracy_decimals=1
    )
    .extend(cv.polling_component_schema("5s"))
    .extend(i2c.i2c_device_schema(0x10))
)


async def to_code(config: ConfigType) -> None:
    var = await i2c.new_i2c_component(config)
    await sensor.register_sensor(var, config)
