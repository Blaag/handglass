SELECT * FROM (
  WITH RECURSIVE
  clock(anchor, midnight, tomorrow) AS (
    SELECT ((unixepoch() - 20) / 300) * 300,
      {{ as_timestamp(today_at()) | int }}, {{ as_timestamp(today_at() + timedelta(days=1)) | int }}
  ),
  points(i) AS (SELECT 0 UNION ALL SELECT i + 1 FROM points WHERE i < 95),
  ids AS (
    SELECT
      (SELECT metadata_id FROM states_meta WHERE entity_id='sensor.utility_meter_power') grid,
      (SELECT metadata_id FROM states_meta WHERE entity_id='sensor.powerwall_solar_power') solar,
      (SELECT metadata_id FROM states_meta WHERE entity_id='climate.downstairs') down,
      (SELECT metadata_id FROM states_meta WHERE entity_id='climate.upstairs') up,
      (SELECT metadata_id FROM states_meta WHERE entity_id='weather.kapa') outside,
      (SELECT metadata_id FROM states_meta WHERE entity_id='sensor.model_y_odometer') odo,
      (SELECT metadata_id FROM states_meta WHERE entity_id='sensor.model_y_battery_range') car_range
  ),
  stamps AS (
    SELECT i, anchor-(95-i)*300 AS grid_at, anchor-(95-i)*900 AS temp_at,
      midnight+(tomorrow-midnight-1)*i/95 AS sun_at, anchor
    FROM points, clock
  ),
  samples AS (
    SELECT i,
      (SELECT s.state FROM states s WHERE metadata_id=grid AND s.last_updated_ts BETWEEN grid_at-900 AND grid_at ORDER BY s.last_updated_ts DESC,s.state_id DESC LIMIT 1) AS grid_power,
      (SELECT s.state FROM states s WHERE metadata_id=solar AND sun_at<=anchor AND s.last_updated_ts BETWEEN sun_at-1800 AND sun_at ORDER BY s.last_updated_ts DESC,s.state_id DESC LIMIT 1) AS solar_power,
      (SELECT CASE WHEN s.state NOT IN ('unavailable','unknown') THEN json_extract(a.shared_attrs,'$.current_temperature') END FROM states s LEFT JOIN state_attributes a ON a.attributes_id=s.attributes_id WHERE metadata_id=down AND s.last_updated_ts<=temp_at ORDER BY s.last_updated_ts DESC,s.state_id DESC LIMIT 1) AS down_f,
      (SELECT CASE WHEN s.state NOT IN ('unavailable','unknown') THEN json_extract(a.shared_attrs,'$.current_temperature') END FROM states s LEFT JOIN state_attributes a ON a.attributes_id=s.attributes_id WHERE metadata_id=up AND s.last_updated_ts<=temp_at ORDER BY s.last_updated_ts DESC,s.state_id DESC LIMIT 1) AS up_f,
      (SELECT CASE WHEN s.state NOT IN ('unavailable','unknown') THEN json_extract(a.shared_attrs,'$.temperature') END FROM states s LEFT JOIN state_attributes a ON a.attributes_id=s.attributes_id WHERE metadata_id=outside AND s.last_updated_ts<=temp_at ORDER BY s.last_updated_ts DESC,s.state_id DESC LIMIT 1) AS outside_f
    FROM stamps, ids
  ),
  packed AS (
    SELECT printf('%02X', CASE WHEN ltrim(grid_power,'-') GLOB '[0-9]*' AND ltrim(grid_power,'-') NOT GLOB '*[^0-9.]*'
      THEN max(0,min(254,127+CAST(round(grid_power/200.0) AS INTEGER))) ELSE 255 END) AS grid,
      printf('%02X', CASE WHEN solar_power GLOB '[0-9]*' AND solar_power NOT GLOB '*[^0-9.]*'
      THEN min(254,CAST(round(solar_power*20) AS INTEGER)) ELSE 255 END) AS solar,
      printf('%02X', CASE WHEN down_f BETWEEN -20 AND 107 THEN CAST(round((down_f+20)*2) AS INTEGER) ELSE 255 END) AS down,
      printf('%02X', CASE WHEN up_f BETWEEN -20 AND 107 THEN CAST(round((up_f+20)*2) AS INTEGER) ELSE 255 END) AS up,
      printf('%02X', CASE WHEN outside_f BETWEEN -20 AND 107 THEN CAST(round((outside_f+20)*2) AS INTEGER) ELSE 255 END) AS outside
    FROM samples ORDER BY i
  ),
  car AS (
    SELECT
      (SELECT CAST(state AS REAL) FROM states WHERE metadata_id=odo AND last_updated_ts BETWEEN midnight-604800 AND unixepoch() AND state GLOB '[0-9]*' ORDER BY last_updated_ts DESC,state_id DESC LIMIT 1) AS latest,
      (SELECT CAST(state AS REAL) FROM states WHERE metadata_id=odo AND last_updated_ts BETWEEN midnight-604800 AND midnight AND state GLOB '[0-9]*' ORDER BY last_updated_ts DESC,state_id DESC LIMIT 1) AS baseline,
      (SELECT CAST(state AS REAL) FROM states WHERE metadata_id=car_range AND last_updated_ts>=unixepoch()-604800 AND state GLOB '[0-9]*' ORDER BY last_updated_ts DESC,state_id DESC LIMIT 1) AS last_range
    FROM ids,clock
  )
  SELECT (SELECT anchor FROM clock) AS snapshot,
    group_concat(grid,'') AS grid, (SELECT midnight FROM clock)||':'||group_concat(solar,'') AS solar,
    group_concat(down,'') AS downstairs, group_concat(up,'') AS upstairs, group_concat(outside,'') AS outdoor,
    (SELECT round(latest-baseline,2) FROM car WHERE latest>=baseline) AS miles,
    (SELECT last_range FROM car) AS last_range,
    {{ (as_timestamp(now()) - as_timestamp(states('sensor.bluetti_proxy_ac180_last_advertisement'))) | int if as_timestamp(states('sensor.bluetti_proxy_ac180_last_advertisement'), none) is not none else 99999 }} AS bluetti_age
  FROM packed
)
