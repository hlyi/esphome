from functools import partial

from esphome import automation
import esphome.codegen as cg
from esphome.components import light
import esphome.config_validation as cv
from esphome.const import CONF_ID, CONF_INTERVAL, CONF_OUTPUT_ID, CONF_RATE
from esphome.core import ID
from esphome.cpp_generator import MockObj, TemplateArgsType
from esphome.types import ConfigType

from . import CONF_KASA_SWITCH_ID, KasaSwitchComponent

DEPENDENCIES = ["kasa_switch"]

CONF_ENABLE = "enable"
CONF_FLOOR_REFERENCE = "floor_reference"
CONF_INITIAL_DELAY = "initial_delay"
CONF_SINGLE_STEP_RATE = "single_step_rate"
FLOOR_REFERENCE_MIN = 1000
FLOOR_REFERENCE_MAX = 7700
FLOOR_REFERENCE_DEFAULT = 5582

kasa_switch_ns = cg.esphome_ns.namespace("kasa_switch")
KasaSwitchLight = kasa_switch_ns.class_(
    "KasaSwitchLight", light.LightOutput, cg.Component
)

DIM_ACTION_SCHEMA = automation.maybe_simple_id(
    {
        cv.Required(CONF_ID): cv.use_id(light.LightState),
        cv.Required(CONF_ENABLE): cv.boolean,
    }
)


async def _dim_action_to_code(
    config: ConfigType,
    action_id: ID,
    template_arg: cg.TemplateArguments,
    args: TemplateArgsType,
    *,
    up: bool,
) -> MockObj:
    light_ref = automation.parent_ref(await cg.get_variable(config[CONF_ID]))
    method = "dim_up" if up else "dim_down"
    enable = "true" if config[CONF_ENABLE] else "false"
    statements = [
        f"static_cast<{KasaSwitchLight} *>({light_ref}->get_output())->{method}({enable});"
    ]
    return automation.apply_statements_action(action_id, template_arg, args, statements)


for _name, _up in (("kasa_switch.dim_up", True), ("kasa_switch.dim_down", False)):
    automation.register_action(
        _name,
        automation.ApplyAction,
        DIM_ACTION_SCHEMA,
        synchronous=True,
    )(partial(_dim_action_to_code, up=_up))

CONFIG_SCHEMA = light.BRIGHTNESS_ONLY_LIGHT_SCHEMA.extend(
    {
        cv.GenerateID(CONF_OUTPUT_ID): cv.declare_id(KasaSwitchLight),
        cv.GenerateID(CONF_KASA_SWITCH_ID): cv.use_id(KasaSwitchComponent),
        cv.Optional(CONF_RATE, default="5%"): cv.All(
            cv.percentage, cv.positive_not_null_float
        ),
        cv.Optional(
            CONF_FLOOR_REFERENCE, default=FLOOR_REFERENCE_DEFAULT
        ): cv.int_range(min=FLOOR_REFERENCE_MIN, max=FLOOR_REFERENCE_MAX),
        cv.Optional(CONF_SINGLE_STEP_RATE): cv.All(
            cv.percentage, cv.positive_not_null_float
        ),
        cv.Optional(CONF_INTERVAL, default="100ms"): cv.All(
            cv.positive_not_null_time_period, cv.positive_time_period_milliseconds
        ),
        cv.Optional(
            CONF_INITIAL_DELAY, default="500ms"
        ): cv.positive_time_period_milliseconds,
    }
).extend(cv.COMPONENT_SCHEMA)


async def to_code(config: ConfigType) -> None:
    var = cg.new_Pvariable(config[CONF_OUTPUT_ID])
    await cg.register_component(var, config)
    hub = await cg.get_variable(config[CONF_KASA_SWITCH_ID])
    cg.add(var.set_hub(hub))
    cg.add(hub.set_floor_reference(config[CONF_FLOOR_REFERENCE]))
    cg.add(var.set_dim_rate(config[CONF_RATE]))
    if (single_step_rate := config.get(CONF_SINGLE_STEP_RATE)) is not None:
        cg.add(var.set_dim_single_step_rate(single_step_rate))
    else:
        cg.add(var.set_dim_single_step_rate(min(1.0, config[CONF_RATE] * 2.0)))
    cg.add(var.set_dim_interval_ms(config[CONF_INTERVAL].total_milliseconds))
    cg.add(var.set_dim_initial_delay_ms(config[CONF_INITIAL_DELAY].total_milliseconds))
    await light.register_light(var, config)
