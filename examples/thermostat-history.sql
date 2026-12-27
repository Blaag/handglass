SELECT * FROM (
  WITH RECURSIVE
  clock(stop) AS (SELECT ((unixepoch()-20)/360)*360),
  ticks(t) AS (SELECT stop-86400 FROM clock UNION ALL SELECT t+60 FROM ticks, clock WHERE t+60<stop),
  ids AS (
    SELECT
      (SELECT metadata_id FROM states_meta WHERE entity_id='climate.downstairs') AS down,
      (SELECT metadata_id FROM states_meta WHERE entity_id='climate.upstairs') AS up,
      (SELECT metadata_id FROM states_meta WHERE entity_id='binary_sensor.upstairs_hvac_running') AS running,
      (SELECT metadata_id FROM states_meta WHERE entity_id='sensor.upstairs_hvac_running_state') AS detail
  ),
  observed AS (
    SELECT (t-stop+86400)/360 AS bucket, (t-stop+86400)%360=180 AS centered,
      d.state AS dm, u.state AS um, da.shared_attrs AS da, ua.shared_attrs AS ua,
      CASE WHEN d.state NOT IN ('off','unavailable','unknown') THEN json_extract(da.shared_attrs,'$.hvac_action') END AS action,
      CASE WHEN u.state NOT IN ('off','unavailable','unknown') AND r.state='on' THEN lower(s.state) END AS description
    FROM ticks CROSS JOIN ids CROSS JOIN clock
    LEFT JOIN states d ON d.state_id=(SELECT state_id FROM states WHERE metadata_id=down AND last_updated_ts<=t ORDER BY last_updated_ts DESC,state_id DESC LIMIT 1)
    LEFT JOIN states u ON u.state_id=(SELECT state_id FROM states WHERE metadata_id=up AND last_updated_ts<=t ORDER BY last_updated_ts DESC,state_id DESC LIMIT 1)
    LEFT JOIN state_attributes da ON da.attributes_id=d.attributes_id
    LEFT JOIN state_attributes ua ON ua.attributes_id=u.attributes_id
    LEFT JOIN states r ON r.state_id=(SELECT state_id FROM states WHERE metadata_id=running AND last_updated_ts<=t ORDER BY last_updated_ts DESC,state_id DESC LIMIT 1)
    LEFT JOIN states s ON s.state_id=(SELECT state_id FROM states WHERE metadata_id=detail AND last_updated_ts<=t ORDER BY last_updated_ts DESC,state_id DESC LIMIT 1)
  ),
  bins AS (
    SELECT bucket,
      max(CASE WHEN centered AND dm NOT IN ('unknown','unavailable') THEN json_extract(da,'$.current_temperature') END) AS dr,
      max(CASE WHEN centered AND um NOT IN ('unknown','unavailable') THEN json_extract(ua,'$.current_temperature') END) AS ur,
      max(CASE WHEN centered AND dm NOT IN ('off','unknown','unavailable') THEN coalesce(json_extract(da,'$.temperature'),json_extract(da,'$.target_temp_low')) END) AS dt,
      max(CASE WHEN centered AND um NOT IN ('off','unknown','unavailable') THEN coalesce(json_extract(ua,'$.temperature'),json_extract(ua,'$.target_temp_low')) END) AS ut,
      max(CASE WHEN centered AND dm IN ('heat_cool','auto') THEN json_extract(da,'$.target_temp_high') END) AS dh,
      max(CASE WHEN centered AND um IN ('heat_cool','auto') THEN json_extract(ua,'$.target_temp_high') END) AS uh,
      char(48 + max(CASE WHEN action='heating' THEN 1 ELSE 0 END) + 2*max(CASE WHEN action='cooling' THEN 1 ELSE 0 END)) AS dx,
      char(48 + max(CASE WHEN description LIKE 'heat%' OR description LIKE 'defrost%' THEN 1 ELSE 0 END) + 2*max(CASE WHEN description LIKE 'cool%' THEN 1 ELSE 0 END)) AS ux
    FROM observed GROUP BY bucket
  ),
  packed AS (
    SELECT bucket, dx, ux,
      printf('%02X',CASE WHEN dr BETWEEN -20 AND 107 THEN round((dr+20)*2) ELSE 255 END) AS dr,
      printf('%02X',CASE WHEN ur BETWEEN -20 AND 107 THEN round((ur+20)*2) ELSE 255 END) AS ur,
      printf('%02X',CASE WHEN dt BETWEEN -20 AND 107 THEN round((dt+20)*2) ELSE 255 END) AS dt,
      printf('%02X',CASE WHEN ut BETWEEN -20 AND 107 THEN round((ut+20)*2) ELSE 255 END) AS ut,
      printf('%02X',CASE WHEN dh BETWEEN -20 AND 107 THEN round((dh+20)*2) ELSE 255 END) AS dh,
      printf('%02X',CASE WHEN uh BETWEEN -20 AND 107 THEN round((uh+20)*2) ELSE 255 END) AS uh
    FROM bins
  )
  SELECT (SELECT stop FROM clock) AS snapshot, group_concat(dr,'') AS down_room, group_concat(ur,'') AS up_room,
    group_concat(dt,'') AS down_target, group_concat(ut,'') AS up_target,
    group_concat(dh,'') AS down_high, group_concat(uh,'') AS up_high,
    group_concat(dx,'') AS down_activity, group_concat(ux,'') AS up_activity
  FROM (SELECT * FROM packed ORDER BY bucket)
)
