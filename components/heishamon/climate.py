import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import climate, sensor
from esphome.const import (
    CONF_ID,
    CONF_TYPE,
    STATE_CLASS_MEASUREMENT,
)

from . import CONF_HEISHAMON_ID, heishamon_ns, HeishamonComponent

DEPENDENCIES = ["heishamon", "climate"]
AUTO_LOAD = ["sensor"]

CONF_ZONE_ID = "zone_id"
CONF_SUPPORTS_HEAT = "supports_heat"
CONF_SUPPORTS_COOL = "supports_cool"

# Room compensation (type: room)
CONF_ROOM_SENSOR = "room_sensor"
CONF_CURVE_SHIFT = "curve_shift"
CONF_GAIN = "gain"
CONF_INTEGRAL_TIME = "integral_time"
CONF_MAX_SHIFT = "max_shift"
CONF_HYSTERESIS = "hysteresis"
CONF_SHIFT_MIN_INTERVAL = "shift_min_interval"
CONF_SENSOR_TIMEOUT = "sensor_timeout"
CONF_OFF_MARGIN = "off_margin"
CONF_DEMAND_MIN_INTERVAL = "demand_min_interval"
CONF_MAX_OFF_TIME = "max_off_time"
CONF_PRESETS = "presets"
CONF_COMFORT = "comfort"
CONF_ECO = "eco"
CONF_AWAY = "away"
CONF_FROST = "frost"

TYPE_WATER = "water"
TYPE_ROOM = "room"

HeishaMonClimate = heishamon_ns.class_(
    "HeishaMonClimate", climate.Climate, cg.Component
)
HeishaMonRoomClimate = heishamon_ns.class_(
    "HeishaMonRoomClimate", climate.Climate, cg.Component
)

WATER_SCHEMA = (
    climate.climate_schema(HeishaMonClimate)
    .extend(
        {
            cv.GenerateID(CONF_HEISHAMON_ID): cv.use_id(HeishamonComponent),
            cv.Required(CONF_ZONE_ID): cv.int_range(min=1, max=2),
            cv.Optional(CONF_SUPPORTS_HEAT, default=True): cv.boolean,
            cv.Optional(CONF_SUPPORTS_COOL, default=False): cv.boolean,
        }
    )
    .extend(cv.COMPONENT_SCHEMA)
)

ROOM_TEMPERATURE = cv.All(cv.temperature, cv.float_range(min=5.0, max=30.0))

PRESETS_SCHEMA = cv.Schema(
    {
        cv.Optional(CONF_COMFORT, default=20.0): ROOM_TEMPERATURE,
        cv.Optional(CONF_ECO, default=18.0): ROOM_TEMPERATURE,
        cv.Optional(CONF_AWAY, default=16.0): ROOM_TEMPERATURE,
        cv.Optional(CONF_FROST, default=8.0): ROOM_TEMPERATURE,
    }
)

ROOM_SCHEMA = (
    climate.climate_schema(HeishaMonRoomClimate)
    .extend(
        {
            cv.GenerateID(CONF_HEISHAMON_ID): cv.use_id(HeishamonComponent),
            cv.Required(CONF_ZONE_ID): cv.int_range(min=1, max=2),
            cv.Required(CONF_ROOM_SENSOR): cv.use_id(sensor.Sensor),
            cv.Optional(CONF_GAIN, default=2.0): cv.float_range(min=0.1, max=10.0),
            cv.Optional(CONF_INTEGRAL_TIME, default="4h"): cv.All(
                cv.positive_time_period_milliseconds,
                cv.Range(min=cv.TimePeriod(minutes=10)),
            ),
            cv.Optional(CONF_MAX_SHIFT, default=5): cv.int_range(min=1, max=5),
            cv.Optional(CONF_HYSTERESIS, default=0.2): cv.float_range(min=0.0, max=0.5),
            cv.Optional(
                CONF_SHIFT_MIN_INTERVAL, default="15min"
            ): cv.positive_time_period_milliseconds,
            cv.Optional(CONF_SENSOR_TIMEOUT, default="30min"): cv.All(
                cv.positive_time_period_milliseconds,
                cv.Range(min=cv.TimePeriod(minutes=1)),
            ),
            cv.Optional(CONF_OFF_MARGIN, default=1.0): cv.float_range(min=0.2, max=5.0),
            cv.Optional(
                CONF_DEMAND_MIN_INTERVAL, default="30min"
            ): cv.positive_time_period_milliseconds,
            # 0 never forces heating back on after a pause
            cv.Optional(
                CONF_MAX_OFF_TIME, default="6h"
            ): cv.positive_time_period_milliseconds,
            cv.Optional(CONF_PRESETS, default={}): PRESETS_SCHEMA,
            cv.Optional(CONF_CURVE_SHIFT): sensor.sensor_schema(
                unit_of_measurement="K",
                accuracy_decimals=0,
                state_class=STATE_CLASS_MEASUREMENT,
                icon="mdi:chart-bell-curve-cumulative",
            ),
        }
    )
    .extend(cv.COMPONENT_SCHEMA)
)

# type: water (default) drives the water temperature, type: room the room temperature
CONFIG_SCHEMA = cv.typed_schema(
    {TYPE_WATER: WATER_SCHEMA, TYPE_ROOM: ROOM_SCHEMA},
    default_type=TYPE_WATER,
    lower=True,
)


async def to_code(config):
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    await climate.register_climate(var, config)

    parent = await cg.get_variable(config[CONF_HEISHAMON_ID])
    cg.add(var.set_parent(parent))
    cg.add(var.set_zone_id(config[CONF_ZONE_ID]))

    if config[CONF_TYPE] == TYPE_WATER:
        cg.add(var.set_supports_heat(config[CONF_SUPPORTS_HEAT]))
        cg.add(var.set_supports_cool(config[CONF_SUPPORTS_COOL]))
        cg.add(parent.register_climate_component(var))
        return

    room_sensor = await cg.get_variable(config[CONF_ROOM_SENSOR])
    cg.add(var.set_room_sensor(room_sensor))
    cg.add(var.set_gain(config[CONF_GAIN]))
    cg.add(var.set_integral_time(config[CONF_INTEGRAL_TIME]))
    cg.add(var.set_max_shift(config[CONF_MAX_SHIFT]))
    cg.add(var.set_hysteresis(config[CONF_HYSTERESIS]))
    cg.add(var.set_shift_min_interval(config[CONF_SHIFT_MIN_INTERVAL]))
    cg.add(var.set_sensor_timeout(config[CONF_SENSOR_TIMEOUT]))
    cg.add(var.set_off_margin(config[CONF_OFF_MARGIN]))
    cg.add(var.set_demand_min_interval(config[CONF_DEMAND_MIN_INTERVAL]))
    cg.add(var.set_max_off_time(config[CONF_MAX_OFF_TIME]))
    presets = config[CONF_PRESETS]
    cg.add(
        var.set_preset_temperatures(
            presets[CONF_COMFORT],
            presets[CONF_ECO],
            presets[CONF_AWAY],
            presets[CONF_FROST],
        )
    )
    if CONF_CURVE_SHIFT in config:
        shift = await sensor.new_sensor(config[CONF_CURVE_SHIFT])
        cg.add(var.set_curve_shift_sensor(shift))
