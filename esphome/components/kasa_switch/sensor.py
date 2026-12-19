import esphome.codegen as cg
from esphome.components import sensor
import esphome.config_validation as cv
from esphome.types import ConfigType

from . import CONF_KASA_SWITCH_ID, KasaSwitchComponent

DEPENDENCIES = ["kasa_switch"]

kasa_switch_ns = cg.esphome_ns.namespace("kasa_switch")
KasaSwitchVoltageSensor = kasa_switch_ns.class_(
    "KasaSwitchVoltageSensor", sensor.Sensor, cg.PollingComponent
)

CONFIG_SCHEMA = (
    sensor.sensor_schema(
        KasaSwitchVoltageSensor, kind=sensor.VOLTAGE, accuracy_decimals=1
    )
    .extend(cv.polling_component_schema("5s"))
    .extend(
        {
            cv.GenerateID(CONF_KASA_SWITCH_ID): cv.use_id(KasaSwitchComponent),
        }
    )
)


async def to_code(config: ConfigType) -> None:
    var = await sensor.new_sensor(config)
    await cg.register_component(var, config)
    hub = await cg.get_variable(config[CONF_KASA_SWITCH_ID])
    cg.add(var.set_hub(hub))
