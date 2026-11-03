# Climate (Thermostat) Component

The HeishaMon climate component provides thermostat functionality for Panasonic Aquarea heat pumps, allowing you to control heating and cooling zones directly from ESPHome.

## Overview

This component creates climate entities (thermostats) that can:
- Control zone heating and cooling independently
- Set target temperatures for each zone
- Monitor current temperatures
- Handle multiple operation modes (Heat, Cool, Off)
- Coordinate with the heat pump's global operation modes

## Configuration

### Basic Configuration

```yaml
climate:
  # Zone 1 Heating Thermostat
  - platform: heishamon
    heishamon_id: heisha_main
    name: "Zone 1 Heating"
    zone_id: 1
    supports_heat: true
    supports_cool: false
    
  # Zone 2 Heating Thermostat  
  - platform: heishamon
    heishamon_id: heisha_main
    name: "Zone 2 Heating"
    zone_id: 2
    supports_heat: true
    supports_cool: false
```

### Advanced Configuration with Cooling

```yaml
climate:
  # Zone 1 - Separate heating and cooling thermostats
  - platform: heishamon
    heishamon_id: heisha_main
    name: "Zone 1 Heating"
    zone_id: 1
    supports_heat: true
    supports_cool: false
    
  - platform: heishamon
    heishamon_id: heisha_main
    name: "Zone 1 Cooling"
    zone_id: 1
    supports_heat: false
    supports_cool: true
    
  # Zone 2 - Separate heating and cooling thermostats
  - platform: heishamon
    heishamon_id: heisha_main
    name: "Zone 2 Heating"
    zone_id: 2
    supports_heat: true
    supports_cool: false
    
  - platform: heishamon
    heishamon_id: heisha_main
    name: "Zone 2 Cooling"
    zone_id: 2
    supports_heat: false
    supports_cool: true
```

## Configuration Variables

- **type** (*Optional*, string): `water` (default) for the thermostats described
  here, `room` for the [room compensation](#room-compensation-type-room) thermostat.
- **heishamon_id** (**Required**, [ID](https://esphome.io/guides/configuration-types.html#config-id)): The ID of the HeishaMon component.
- **zone_id** (**Required**, int): The zone number (1 or 2).
- **supports_heat** (*Optional*, boolean): Whether this thermostat controls heating. Defaults to `true`.
- **supports_cool** (*Optional*, boolean): Whether this thermostat controls cooling. Defaults to `false`.
- **name** (*Optional*, string): The name of the climate entity.
- All other options from [Climate](https://esphome.io/components/climate/index.html).

## Behavior

### Target Temperature

What the target means depends on how the zone is set up on the heat pump:

| Zone sensor (TOP111/112) | Heating/cooling mode (TOP76/81) | Target shown and set |
|---|---|---|
| Water temperature, External thermostat | Compensation curve | Water temperature = curve value + shift |
| Water temperature, External thermostat | Direct | Water temperature (absolute) |
| Internal thermostat, Thermistor | any | Room temperature (absolute) |

On the compensation curve the heat pump only accepts a **shift of -5 to +5 K**
(the raw TOP27 value). The thermostat therefore computes the curve's water
temperature for the current outdoor temperature (TOP14 and the curve settings
TOP29-32), displays `curve + shift`, and turns a new target into the matching
shift. A target beyond ±5 K of the curve is clamped, with a warning in the log.
The displayed value moves with the outdoor temperature, as the curve does.

Visual ranges: 20-65 °C (water, heating), 5-25 °C (water, cooling),
10-30 °C (room), step 1 °C.

### Operation Modes

- **Heat**: switches the operation mode to *Heat* (or *Heat+DHW* when hot water
  was enabled), adds the zone to the active zones and powers the heat pump on if needed
- **Cool**: same with *Cool* / *Cool+DHW* (requires `supports_cool: true`)
- **Off**: if the other zone is active, only this zone is removed; otherwise the
  heat pump goes to *DHW only* when hot water was enabled, or is powered off

The displayed mode always reflects the heat pump state (power, operation mode,
active zones); *Auto* modes show as Heat or Cool depending on the active side.

## Room Compensation (`type: room`)

A thermostat whose target and current temperature are **room** temperatures, for
a zone that stays on its compensation curve. The heat pump keeps following its
curve, so it modulates instead of starting and stopping on a room thermostat
contact; the thermostat only moves the curve shift (-5 to +5 K, whole degrees)
from a room temperature sensor.

```yaml
climate:
  - platform: heishamon
    type: room
    heishamon_id: heisha_main
    name: "Room Thermostat"
    zone_id: 1
    room_sensor: living_room_temperature
    presets:
      comfort: 20
      eco: 18
      away: 16
      frost: 8
    curve_shift:
      name: "Curve Shift"
```

The zone must use the compensation curve with *Water temperature* or *External
thermostat* as zone sensor; with the heat pump's own room sensor (internal
thermostat, thermistor) the request is a room temperature, not a shift, and the
thermostat stays idle with a warning in the log.

### Room Compensation Variables

- **room_sensor** (**Required**, [ID](https://esphome.io/guides/configuration-types.html#config-id)):
  sensor giving the room temperature. `NAN` means unknown.
- **gain** (*Optional*, float): K of shift per K of room error. Defaults to `2.0`.
- **integral_time** (*Optional*, [Time](https://esphome.io/guides/configuration-types.html#config-time)):
  time for the integral to add as much as the proportional action; it corrects a
  curve that is slightly too high or too low. Defaults to `4h`.
- **max_shift** (*Optional*, int, 1-5): largest shift used. Defaults to `5`.
- **hysteresis** (*Optional*, float): K past the half degree before the shift
  moves, so it does not flap. Defaults to `0.2`.
- **shift_min_interval** (*Optional*, Time): minimum time between two automatic
  shift changes (a hand-set target or preset applies after 5 s). Defaults to `15min`.
- **sensor_timeout** (*Optional*, Time): the room temperature counts as lost when
  no value came for this long. Defaults to `30min`.
- **off_margin** (*Optional*, float): K above target, with the shift already at
  `-max_shift`, before the zone is switched off. Defaults to `1.0`.
- **demand_min_interval** (*Optional*, Time): minimum time between two automatic
  zone on/off changes. Defaults to `30min`.
- **max_off_time** (*Optional*, Time): longest automatic pause; heating comes back
  on after it, and pauses again if the room is still too warm. `0s` disables it.
  Defaults to `6h`.
- **presets** (*Optional*): room temperatures of the *Comfort*, *Eco*, *Away* and
  *Hors-gel* (frost guard) presets, keys `comfort`, `eco`, `away`, `frost`.
  Defaults to 20, 18, 16 and 8 °C.
- **curve_shift** (*Optional*, [Sensor](https://esphome.io/components/sensor/index.html)):
  publishes the shift the heat pump applies.

### How It Regulates

- **PI controller**: `shift = gain × (error + ∫error dt / integral_time)`, with
  `error = target - room`, clamped to `±max_shift`. The integral stops growing
  while the shift is saturated in the direction of the error (anti-windup).
- **Writes**: only when the whole-degree shift changes, at most every
  `shift_min_interval`.
- **Beyond the shift's reach**: ±5 K on the water temperature cannot hold a much
  lower room target (night set-back, frost guard, a sunny mid-season day). When
  the shift is at `-max_shift` and the room is `off_margin` above target, the zone
  demand is switched off (action *Idle*); it is switched back on once the room is
  under target, or after `max_off_time`. Both changes respect
  `demand_min_interval`. The pause survives a reboot.
- **Room temperature lost** (`NAN`, or nothing for `sensor_timeout`): the shift
  goes back to 0 and paused heating comes back on, so the house stays heated on
  the bare curve. Until a first room temperature arrives after boot, the
  thermostat leaves the heat pump untouched.
- **Mode**: *Heat* and *Off* drive the zone demand like the water thermostat
  (Off sends *DHW only* when hot water is enabled, so domestic hot water keeps
  running; the shift is reset to 0). Heating switched on or off elsewhere (remote
  controller, another entity) is followed after a 2-minute settling delay.
- **Target**: a preset sets its temperature; a hand-set target clears the preset.

Do not drive the shift from a water thermostat on the same zone at the same time:
the room thermostat overwrites it at its next change.

#### Room Temperature from Home Assistant

A `homeassistant` sensor only publishes on change and keeps its last value when
Home Assistant goes away, which would look like a valid, frozen reading. Wrap it
in a template sensor that re-publishes every minute and returns `NAN` while Home
Assistant is not connected:

```yaml
sensor:
  - platform: homeassistant
    id: living_room_temperature_ha
    entity_id: sensor.living_room_temperature
    internal: true

  - platform: template
    id: living_room_temperature
    update_interval: 60s
    lambda: |-
      if (!api::global_api_server->is_connected_with_state_subscription())
        return NAN;
      return id(living_room_temperature_ha).state;
```

A sensor measured on an ESPHome device and sent directly (local sensor, or
[packet transport](https://esphome.io/components/packet_transport/)) avoids the
dependency on Home Assistant altogether.

### Integration with Home Assistant

The climate entities will appear in Home Assistant as standard thermostats with:

- Current temperature display
- Target temperature control
- Mode selection (Off, Heat, Cool)
- Standard thermostat card interface

## Examples

### Simple Single Zone Setup

```yaml
heishamon:
  id: heisha_main
  # ... other heishamon config

climate:
  - platform: heishamon
    heishamon_id: heisha_main
    name: "Main Zone Heating"
    zone_id: 1
    supports_heat: true
```

### Dual Zone with Heating and Cooling

```yaml
heishamon:
  id: heisha_main
  # ... other heishamon config

climate:
  # Zone 1
  - platform: heishamon
    heishamon_id: heisha_main
    name: "Living Room Heating"
    zone_id: 1
    supports_heat: true
    
  - platform: heishamon
    heishamon_id: heisha_main
    name: "Living Room Cooling"
    zone_id: 1
    supports_cool: true
    
  # Zone 2  
  - platform: heishamon
    heishamon_id: heisha_main
    name: "Bedroom Heating"
    zone_id: 2
    supports_heat: true
    
  - platform: heishamon
    heishamon_id: heisha_main
    name: "Bedroom Cooling"
    zone_id: 2
    supports_cool: true
```

### With Home Assistant Automations

You can create automations in Home Assistant to control the thermostats:

```yaml
# Home Assistant automation example
automation:
  - alias: "Morning Heating"
    trigger:
      platform: time
      at: "06:00:00"
    action:
      - service: climate.set_temperature
        entity_id: climate.living_room_heating
        data:
          temperature: 22
          hvac_mode: heat
```

## Troubleshooting

### No Temperature Updates

- Ensure the HeishaMon component is receiving data from the heat pump
- Check that zone temperature sensors are configured in the HeishaMon topics
- Verify UART connection and communication

### Mode Changes Not Working

- Mode commands require active mode (`listen_only: false`)
- Check the log for `Zone N demand` lines and the following heat pump frame

### Target Is Empty

- On the compensation curve the target needs the curve settings and the outdoor
  temperature; it appears with the first full heat pump frame

## Related Components

- [HeishaMon Core Component](../README.md)
- [HeishaMon Sensors](SENSORS.md)
- [HeishaMon Switches](SWITCHES.md)

## Note

This climate component is designed specifically for Panasonic Aquarea heat pumps compatible with HeishaMon. The behavior may vary depending on your specific heat pump model and configuration.
