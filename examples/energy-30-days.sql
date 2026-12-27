SELECT * FROM (
  WITH days(day, start_ts, end_ts, warm, peak_start, peak_end) AS (VALUES
{%- for offset in range(30, 0, -1) %}
{%- set d = today_at() - timedelta(days=offset) %}
{%- set w = d.weekday() %}
{%- set m = d.month %}
{%- set n = d.day %}
{%- set holiday = (m,n) in [(1,1),(7,4),(11,11),(12,25)] or (w==0 and ((m in [1,2] and 15<=n<=21) or (m==5 and n>=25) or (m==9 and n<=7) or (m==10 and 8<=n<=14))) or (w==3 and m==11 and 22<=n<=28) %}
    ('{{ d.strftime('%Y-%m-%d') }}', {{ as_timestamp(d)|int }}, {{ as_timestamp(d+timedelta(days=1))|int }},
      {{ 1 if m in [6,7,8,9] else 0 }},
      {{ as_timestamp(d+timedelta(hours=17))|int-3600 if w<5 and not holiday else 0 }},
      {{ as_timestamp(d+timedelta(hours=21))|int-3600 if w<5 and not holiday else 0 }}){{ ',' if not loop.last }}
{%- endfor %}
  ),
  sources(key, entity, factor) AS (VALUES
    ('house','sensor.powerwall_home_usage',1.0),
    ('solar','sensor.powerwall_solar_generated',1.0),
    ('import','sensor.utility_import_total',0.001),
    ('export','sensor.utility_export_total',0.001),
    ('peak','sensor.grid_energy_import_peak',0.001),
    ('offpeak','sensor.grid_energy_import_offpeak',0.001)
  ),
  bounds AS (
    SELECT day, warm, key, factor,
      (SELECT sum FROM statistics WHERE metadata_id=m.id AND start_ts=days.start_ts-3600) AS before,
      (SELECT sum FROM statistics WHERE metadata_id=m.id AND start_ts=days.end_ts-3600) AS after
    FROM days CROSS JOIN sources LEFT JOIN statistics_meta m ON m.statistic_id=sources.entity
  ),
  totals AS (
    SELECT day, warm, key, CASE WHEN after>=before THEN (after-before)*factor END AS kwh
    FROM bounds
  ),
  split AS (
    SELECT day, warm,
      max(CASE WHEN key='house' THEN kwh END) AS house,
      max(CASE WHEN key='solar' THEN kwh END) AS solar,
      max(CASE WHEN key='import' THEN kwh END) AS imported,
      max(CASE WHEN key='export' THEN kwh END) AS exported,
      max(CASE WHEN key='peak' THEN kwh END) AS peak,
      max(CASE WHEN key='offpeak' THEN kwh END) AS offpeak
    FROM totals GROUP BY day,warm
  ),
  raw_peak AS (
    SELECT day, CASE WHEN peak_start=0 THEN 0.0 ELSE 0.001 *
      ((SELECT sum FROM statistics WHERE metadata_id=m.id AND start_ts=peak_end) -
       (SELECT sum FROM statistics WHERE metadata_id=m.id AND start_ts=peak_start)) END AS value
    FROM days LEFT JOIN statistics_meta m ON m.statistic_id='sensor.utility_import_total'
  ),
  reconciled AS (
    SELECT split.*,
      CASE WHEN abs(peak+offpeak-imported)<=0.10 THEN peak
           WHEN value BETWEEN 0 AND imported THEN value END AS priced_peak,
      CASE WHEN abs(peak+offpeak-imported)<=0.10 THEN offpeak
           WHEN value BETWEEN 0 AND imported THEN imported-value END AS priced_offpeak
    FROM split JOIN raw_peak USING(day)
  ),
  priced AS (
    SELECT day, house, solar, imported, exported,
      priced_peak*(CASE WHEN warm=1 THEN 0.213 ELSE 0.183 END) AS peak_cost,
      priced_offpeak*(CASE WHEN warm=1 THEN 0.079 ELSE 0.068 END) AS offpeak_cost
    FROM reconciled
  ),
  gas_days(day, therms, cost, downstairs, upstairs, water, inferred) AS (VALUES
{%- set ledger = state_attr('sensor.estimated_gas_usage','daily') or {} %}
{%- set rate = states('input_number.gas_price_per_therm') | float(0) %}
{%- for offset in range(30,0,-1) %}
  {%- set day = (today_at()-timedelta(days=offset)).strftime('%Y-%m-%d') %}
  {%- set entry = ledger.get(day) %}
  {%- if entry and not entry.get('partial',true) and is_number(entry.get('total')) and entry.get('therms') %}
    {%- set fallback = not is_number(entry.get('cost')) and rate > 0 %}
    ('{{ day }}', {{ entry.total|float }}, {{ (entry.total * rate)|round(4) if fallback else entry.cost|float if is_number(entry.get('cost')) else 'NULL' }},
      {{ entry.therms.downstairs|float }}, {{ entry.therms.upstairs|float }}, {{ entry.therms.water_heater|float }}, {{ 1 if fallback else 0 }}){{ ',' if not loop.last }}
  {%- else %}
    ('{{ day }}', NULL, NULL, NULL, NULL, NULL, 0){{ ',' if not loop.last }}
  {%- endif %}
{%- endfor %}
  ),
  gas AS (
    SELECT sum(therms) AS therms, sum(cost) AS cost, sum(downstairs) AS downstairs, sum(upstairs) AS upstairs,
      sum(water) AS water, count(therms) AS covered, count(cost) AS priced, sum(inferred) AS inferred,
      group_concat(coalesce(round(therms,3),'nan'),',') AS daily_therms,
      group_concat(coalesce(round(cost,3),'nan'),',') AS daily_cost
    FROM (SELECT * FROM gas_days ORDER BY day)
  )
  SELECT max(day) AS through,
    (SELECT min(day) || ',' || max(day) FROM priced) || ',' ||
      coalesce(round(sum(house),3),'nan') || ',' || coalesce(round(sum(solar),3),'nan') || ',' ||
      coalesce(round(sum(imported),3),'nan') || ',' || coalesce(round(sum(exported),3),'nan') || ',' ||
      min(count(house),count(solar),count(imported),count(exported)) || ',' ||
      coalesce(round(sum(peak_cost),4),'nan') || ',' || coalesce(round(sum(offpeak_cost),4),'nan') || ',' || count(peak_cost) || ',' ||
      (SELECT coalesce(therms,'nan') || ',' || coalesce(cost,'nan') || ',' || covered FROM gas) AS totals,
    group_concat(coalesce(round(peak_cost+offpeak_cost,3),'nan'),',') AS cost_days,
    (SELECT min(day) || ',' || max(day) FROM priced) || ',' ||
      (SELECT coalesce(round(therms,3),'nan') || ',' || coalesce(round(cost,3),'nan') || ',' ||
        coalesce(round(downstairs,3),'nan') || ',' || coalesce(round(upstairs,3),'nan') || ',' ||
        coalesce(round(water,3),'nan') || ',' || covered || ',' || priced || ',' || inferred FROM gas) ||
        ',{{ states('input_number.gas_fixed_charge')|float(0) }}' AS gas_summary,
    (SELECT daily_therms FROM gas) AS gas_therm_days,
    (SELECT daily_cost FROM gas) AS gas_cost_days
  FROM (SELECT * FROM priced ORDER BY day)
)
