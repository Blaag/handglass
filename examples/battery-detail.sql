SELECT * FROM (
  WITH RECURSIVE
  clock(stamp) AS (SELECT ((unixepoch()-20)/900)*900),
  steps(i) AS (SELECT 0 UNION ALL SELECT i+1 FROM steps WHERE i<95),
  ids AS (SELECT
    (SELECT metadata_id FROM states_meta WHERE entity_id='sensor.powerwall_percentage_charged') AS powerwall,
    (SELECT metadata_id FROM states_meta WHERE entity_id='sensor.bluetti_ac180_battery_soc') AS bluetti,
    (SELECT metadata_id FROM states_meta WHERE entity_id='sensor.model_y_last_known_battery') AS car,
    (SELECT metadata_id FROM states_meta WHERE entity_id='sensor.powerwall_battery_power') AS pw_kw,
    (SELECT metadata_id FROM states_meta WHERE entity_id='sensor.powerwall_load_power') AS pw_load,
    (SELECT metadata_id FROM states_meta WHERE entity_id='sensor.bluetti_ac180_ac_input_power') AS ac_in,
    (SELECT metadata_id FROM states_meta WHERE entity_id='sensor.bluetti_ac180_ac_output_power') AS ac_out,
    (SELECT metadata_id FROM states_meta WHERE entity_id='sensor.bluetti_proxy_ac180_last_advertisement') AS ble,
    (SELECT metadata_id FROM states_meta WHERE entity_id='sensor.model_y_odometer') AS odo),
  timeline AS (SELECT i,stamp-(95-i)*900 AS t FROM steps,clock),
  values_at AS (
    SELECT i,t,
      (SELECT state FROM states WHERE metadata_id=powerwall AND last_updated_ts<=t ORDER BY last_updated_ts DESC,state_id DESC LIMIT 1) AS p,
      (SELECT state FROM states WHERE metadata_id=bluetti AND last_updated_ts BETWEEN t-1800 AND t ORDER BY last_updated_ts DESC,state_id DESC LIMIT 1) AS b,
      (SELECT state FROM states WHERE metadata_id=car AND last_updated_ts<=t ORDER BY last_updated_ts DESC,state_id DESC LIMIT 1) AS c,
      (SELECT state FROM states WHERE metadata_id=pw_kw AND last_updated_ts<=t ORDER BY last_updated_ts DESC,state_id DESC LIMIT 1) AS kw,
      (SELECT state FROM states WHERE metadata_id=pw_load AND last_updated_ts BETWEEN t-900 AND t ORDER BY last_updated_ts DESC,state_id DESC LIMIT 1) AS load,
      (SELECT state FROM states WHERE metadata_id=ac_in AND last_updated_ts<=t ORDER BY last_updated_ts DESC,state_id DESC LIMIT 1) AS aci,
      (SELECT state FROM states WHERE metadata_id=ac_out AND last_updated_ts<=t ORDER BY last_updated_ts DESC,state_id DESC LIMIT 1) AS aco,
      (SELECT unixepoch(state) FROM states WHERE metadata_id=ble AND last_updated_ts BETWEEN t-180 AND t ORDER BY last_updated_ts DESC,state_id DESC LIMIT 1) AS seen,
      (SELECT state FROM states WHERE metadata_id=odo AND last_updated_ts BETWEEN t-604800 AND t ORDER BY last_updated_ts DESC,state_id DESC LIMIT 1) AS odometer
    FROM timeline,ids
  ),
  odometers AS (
    SELECT *, CASE WHEN odometer GLOB '[0-9]*' AND odometer NOT GLOB '*[^0-9.]*' THEN CAST(odometer AS REAL) END AS mi
    FROM values_at
  ),
  distances AS (
    SELECT *, mi - first_value(mi) OVER (ORDER BY i) AS driven,
      max(mi) OVER (ORDER BY i ROWS BETWEEN UNBOUNDED PRECEDING AND 1 PRECEDING) AS previous_max
    FROM odometers
  )
  SELECT (SELECT stamp FROM clock) AS snapshot,
    group_concat(printf('%02X',CASE WHEN p GLOB '[0-9]*' AND p NOT GLOB '*[^0-9.]*' AND cast(p AS real) BETWEEN 0 AND 100 THEN round(p*2) ELSE 255 END),'') AS powerwall,
    group_concat(printf('%02X',CASE WHEN b GLOB '[0-9]*' AND b NOT GLOB '*[^0-9.]*' AND cast(b AS real) BETWEEN 0 AND 100 THEN round(b*2) ELSE 255 END),'') AS bluetti,
    group_concat(printf('%02X',CASE WHEN c GLOB '[0-9]*' AND c NOT GLOB '*[^0-9.]*' AND cast(c AS real) BETWEEN 0 AND 100 THEN round(c*2) ELSE 255 END),'') AS car,
    group_concat(printf('%04X',CASE WHEN load GLOB '[0-9]*' AND load NOT GLOB '*[^0-9.]*' AND ltrim(kw,'-') GLOB '[0-9]*' AND ltrim(kw,'-') NOT GLOB '*[^0-9.]*' AND CAST(kw AS REAL) BETWEEN -327.68 AND 327.66 THEN round(kw*100)+32768 ELSE 65535 END),'') AS powerwall_kw,
    group_concat(printf('%04X',CASE WHEN seen BETWEEN t-180 AND t AND aci GLOB '[0-9]*' AND aci NOT GLOB '*[^0-9.]*' AND CAST(aci AS REAL) BETWEEN 0 AND 65534 THEN round(aci) ELSE 65535 END),'') AS bluetti_ac_in,
    group_concat(printf('%04X',CASE WHEN seen BETWEEN t-180 AND t AND aco GLOB '[0-9]*' AND aco NOT GLOB '*[^0-9.]*' AND CAST(aco AS REAL) BETWEEN 0 AND 65534 THEN round(aco) ELSE 65535 END),'') AS bluetti_ac_out,
    group_concat(printf('%04X',CASE WHEN driven BETWEEN 0 AND 6553.4 AND (previous_max IS NULL OR mi >= previous_max) THEN round(driven*10) ELSE 65535 END),'') AS car_miles
  FROM (SELECT * FROM distances ORDER BY i)
)
