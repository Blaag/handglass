SELECT * FROM (
  WITH RECURSIVE
  clock(stamp) AS (SELECT ((unixepoch()-20)/900)*900),
  steps(i) AS (SELECT 0 UNION ALL SELECT i+1 FROM steps WHERE i<95),
  ids AS (SELECT
    (SELECT metadata_id FROM states_meta WHERE entity_id='sensor.powerwall_percentage_charged') AS powerwall,
    (SELECT metadata_id FROM states_meta WHERE entity_id='sensor.bluetti_ac180_battery_soc') AS bluetti,
    (SELECT metadata_id FROM states_meta WHERE entity_id='sensor.model_y_last_known_battery') AS car),
  timeline AS (SELECT i,stamp-(95-i)*900 AS t FROM steps,clock),
  values_at AS (
    SELECT i,
      (SELECT state FROM states WHERE metadata_id=powerwall AND last_updated_ts<=t ORDER BY last_updated_ts DESC,state_id DESC LIMIT 1) AS p,
      (SELECT state FROM states WHERE metadata_id=bluetti AND last_updated_ts BETWEEN t-1800 AND t ORDER BY last_updated_ts DESC,state_id DESC LIMIT 1) AS b,
      (SELECT state FROM states WHERE metadata_id=car AND last_updated_ts<=t ORDER BY last_updated_ts DESC,state_id DESC LIMIT 1) AS c
    FROM timeline,ids
  )
  SELECT (SELECT stamp FROM clock) AS snapshot,
    group_concat(printf('%02X',CASE WHEN p GLOB '[0-9]*' AND p NOT GLOB '*[^0-9.]*' AND cast(p AS real) BETWEEN 0 AND 100 THEN round(p*2) ELSE 255 END),'') AS powerwall,
    group_concat(printf('%02X',CASE WHEN b GLOB '[0-9]*' AND b NOT GLOB '*[^0-9.]*' AND cast(b AS real) BETWEEN 0 AND 100 THEN round(b*2) ELSE 255 END),'') AS bluetti,
    group_concat(printf('%02X',CASE WHEN c GLOB '[0-9]*' AND c NOT GLOB '*[^0-9.]*' AND cast(c AS real) BETWEEN 0 AND 100 THEN round(c*2) ELSE 255 END),'') AS car
  FROM (SELECT * FROM values_at ORDER BY i)
)
