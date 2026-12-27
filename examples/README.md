# Home Assistant data examples

`home-entities.yaml` is the list of consumers and their expected attributes. Replace entity IDs in that file and in the sample queries to match your installation. HAndglass consumes data from HA; it does not build your utility sensors or gas ledger.

## Live readings

- The signed demand meter is in **W**, with positive import and negative export. The Home net-energy input sums two **Wh** series before converting to kWh.
- House and solar live power are in **kW**. Their daily accumulators are in **kWh** and use their `last_reset` local date to reject yesterday's value.
- Powerwall power is in **kW** (negative when charging); the Bluetti input/output values are in **W**. State of charge is in percent, estimated Bluetti runtime in minutes, and car range and odometer in miles.
- Downstairs uses standard climate attributes including `hvac_action`. Upstairs also maps an optional equipment running sensor and running-state detail. Check the mappings and temperature units before enabling controls.

## History and daily totals

| Example | Entity and state |
|---|---|
| `daily-weather-ha.yaml` | `sensor.cores3_daily_weather`; add this list item under HA's `template:` configuration. The forecast packet is the `five_days` attribute. |
| `dashboard-history.sql` | `sensor.cores3_dashboard_history`, state column `snapshot`; packed five-minute grid and solar history, odometer/range and Bluetti freshness. |
| `battery-detail.sql` | `sensor.cores3_battery_history`, state column `snapshot`; packed 24-hour SOC histories, signed Powerwall kW, Bluetti AC input/output watts, and Model Y cumulative miles. The Powerwall load and Bluetti advertisement entities confirm telemetry coverage; missing inputs leave gaps. |
| `thermostat-history.sql` | `sensor.cores3_thermostat_history`, state column `snapshot`; packed room temperature, setpoint and HVAC activity histories. |
| `energy-30-days.sql` | `sensor.cores3_30_day_energy`, state column `through`; 30 completed local days of electricity and gas summaries and chart data. |

The queries are examples for Home Assistant's SQL integration and SQLite Recorder. Use the state column listed above; the other returned columns become attributes. Replace the example entity IDs before adding them. The 30-day query reflects a Colorado Xcel import-only tariff (no fees, taxes or export credits) and refers to an existing gas estimation ledger and helper inputs. Adapt it for your utility; the tariff and gas estimator are not inferred from your meter data. `sensor.handglass_house_load_history` is an additional input: set its state to `<epoch-seconds>:<192 hex characters>`, with two hex characters per chronological five-minute sample in steps of 0.1 kW and `FF` for gaps.
