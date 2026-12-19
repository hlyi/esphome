import esphome.codegen as cg
from esphome.components import light
import esphome.config_validation as cv
from esphome.const import CONF_OUTPUT_ID
from esphome.types import ConfigType

from . import CONF_KASA_SWITCH_ID, KasaSwitchComponent

DEPENDENCIES = ["kasa_switch"]

kasa_switch_ns = cg.esphome_ns.namespace("kasa_switch")
KasaSwitchLight = kasa_switch_ns.class_(
    "KasaSwitchLight", light.LightOutput, cg.Component
)

CONFIG_SCHEMA = light.BRIGHTNESS_ONLY_LIGHT_SCHEMA.extend(
    {
        cv.GenerateID(CONF_OUTPUT_ID): cv.declare_id(KasaSwitchLight),
        cv.GenerateID(CONF_KASA_SWITCH_ID): cv.use_id(KasaSwitchComponent),
    }
).extend(cv.COMPONENT_SCHEMA)


async def to_code(config: ConfigType) -> None:
    var = cg.new_Pvariable(config[CONF_OUTPUT_ID])
    await cg.register_component(var, config)
    hub = await cg.get_variable(config[CONF_KASA_SWITCH_ID])
    cg.add(var.set_hub(hub))
    await light.register_light(var, config)
