import esphome.codegen as cg
from esphome.components import text_sensor
import esphome.config_validation as cv
from esphome.types import ConfigType

from . import CONF_KASA_SWITCH_ID, KasaSwitchComponent

DEPENDENCIES = ["kasa_switch"]

kasa_switch_ns = cg.esphome_ns.namespace("kasa_switch")
KasaSwitchVersionTextSensor = kasa_switch_ns.class_(
    "KasaSwitchVersionTextSensor", text_sensor.TextSensor, cg.Component
)

CONFIG_SCHEMA = (
    text_sensor.text_sensor_schema(KasaSwitchVersionTextSensor)
    .extend(cv.COMPONENT_SCHEMA)
    .extend(
        {
            cv.GenerateID(CONF_KASA_SWITCH_ID): cv.use_id(KasaSwitchComponent),
        }
    )
)


async def to_code(config: ConfigType) -> None:
    var = await text_sensor.new_text_sensor(config)
    await cg.register_component(var, config)
    hub = await cg.get_variable(config[CONF_KASA_SWITCH_ID])
    cg.add(var.set_hub(hub))
