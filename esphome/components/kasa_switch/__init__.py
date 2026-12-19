import esphome.codegen as cg
from esphome.components import i2c
import esphome.config_validation as cv
from esphome.types import ConfigType

DEPENDENCIES = ["i2c"]
DOMAIN = "kasa_switch"

CONF_KASA_SWITCH_ID = "kasa_switch_id"

kasa_switch_ns = cg.esphome_ns.namespace("kasa_switch")
KasaSwitchComponent = kasa_switch_ns.class_(
    "KasaSwitchComponent", cg.Component, i2c.I2CDevice
)

CONFIG_SCHEMA = (
    cv.Schema({cv.GenerateID(): cv.declare_id(KasaSwitchComponent)})
    .extend(cv.COMPONENT_SCHEMA)
    .extend(i2c.i2c_device_schema(0x10))
)

KASA_SWITCH_DEVICE_SCHEMA = cv.Schema(
    {cv.GenerateID(CONF_KASA_SWITCH_ID): cv.use_id(KasaSwitchComponent)}
)


async def to_code(config: ConfigType) -> None:
    await i2c.new_i2c_component(config)
