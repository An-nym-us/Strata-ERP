// Every fixed SQL statement the monitor sends. Values only ever arrive through $n parameters, never through text joins.

export const SQL_BEGIN = `BEGIN`
export const SQL_COMMIT = `COMMIT`
export const SQL_ROLLBACK = `ROLLBACK`

export const SQL_CREATE_SOURCE_TABLE = `
CREATE TABLE IF NOT EXISTS monitor_source (
  name text PRIMARY KEY,
  kind text NOT NULL CHECK (kind IN ('strata', 'postgres')),
  first_seen timestamptz NOT NULL,
  last_seen timestamptz
)`

export const SQL_CREATE_SAMPLE_TABLE = `
CREATE TABLE IF NOT EXISTS monitor_sample (
  id bigserial PRIMARY KEY,
  source text NOT NULL REFERENCES monitor_source(name) ON DELETE CASCADE,
  kind text NOT NULL CHECK (kind IN ('strata', 'postgres')),
  taken_at timestamptz NOT NULL,
  data jsonb NOT NULL
)`

export const SQL_CREATE_SAMPLE_INDEX = `
CREATE INDEX IF NOT EXISTS monitor_sample_lookup
ON monitor_sample (source, kind, taken_at)`

export const SQL_CREATE_SAMPLE_TIME_INDEX = `
CREATE INDEX IF NOT EXISTS monitor_sample_time
ON monitor_sample (taken_at)`

export const SQL_CREATE_ROLLUP_TABLE = `
CREATE TABLE IF NOT EXISTS monitor_rollup (
  source text NOT NULL REFERENCES monitor_source(name) ON DELETE CASCADE,
  kind text NOT NULL CHECK (kind IN ('strata', 'postgres')),
  step_seconds integer NOT NULL CHECK (step_seconds IN (10, 60)),
  taken_at timestamptz NOT NULL,
  data jsonb NOT NULL,
  PRIMARY KEY (source, kind, step_seconds, taken_at)
)`

export const SQL_CREATE_ROLLUP_PRUNE_INDEX = `
CREATE INDEX IF NOT EXISTS monitor_rollup_prune
ON monitor_rollup (step_seconds, taken_at)`

export const SQL_REGISTER_SOURCE = `
INSERT INTO monitor_source (name, kind, first_seen, last_seen)
VALUES ($1, $2, $3, NULL)
ON CONFLICT (name) DO UPDATE
SET kind = EXCLUDED.kind
WHERE monitor_source.kind = EXCLUDED.kind
RETURNING name`

export const SQL_TOUCH_SOURCE = `
INSERT INTO monitor_source (name, kind, first_seen, last_seen)
VALUES ($1, $2, $3, $3)
ON CONFLICT (name) DO UPDATE
SET last_seen = EXCLUDED.last_seen
WHERE monitor_source.kind = EXCLUDED.kind
RETURNING name`

export const SQL_INSERT_SAMPLE = `
INSERT INTO monitor_sample (source, kind, taken_at, data)
VALUES ($1, $2, $3, $4::jsonb)`

export const SQL_DELETE_SOURCE = `
DELETE FROM monitor_source
WHERE name = $1
RETURNING name`

// Every source with its latest sample up to now ($1): later ones are of a time when the hub's clock was ahead.
export const SQL_LIST_SOURCES = `
SELECT
  monitored_source.name,
  monitored_source.kind,
  monitored_source.first_seen,
  monitored_source.last_seen,
  latest.taken_at AS latest_at,
  latest.data AS latest_data
FROM monitor_source AS monitored_source
LEFT JOIN LATERAL (
  SELECT combined.taken_at, combined.data
  FROM (
    (
      SELECT sample.taken_at, sample.data, 1 AS resolution_order, sample.id AS tie_order
      FROM monitor_sample AS sample
      WHERE sample.source = monitored_source.name
        AND sample.kind = monitored_source.kind
        AND sample.taken_at <= $1
      ORDER BY sample.taken_at DESC, sample.id DESC
      LIMIT 1
    )
    UNION ALL
    (
      SELECT rollup.taken_at, rollup.data, 2 AS resolution_order, 0::bigint AS tie_order
      FROM monitor_rollup AS rollup
      WHERE rollup.source = monitored_source.name
        AND rollup.kind = monitored_source.kind
        AND rollup.step_seconds = 10
        AND rollup.taken_at <= $1
      ORDER BY rollup.taken_at DESC
      LIMIT 1
    )
    UNION ALL
    (
      SELECT rollup.taken_at, rollup.data, 3 AS resolution_order, 0::bigint AS tie_order
      FROM monitor_rollup AS rollup
      WHERE rollup.source = monitored_source.name
        AND rollup.kind = monitored_source.kind
        AND rollup.step_seconds = 60
        AND rollup.taken_at <= $1
      ORDER BY rollup.taken_at DESC
      LIMIT 1
    )
  ) AS combined
  ORDER BY combined.taken_at DESC, combined.resolution_order ASC, combined.tie_order DESC
  LIMIT 1
) AS latest ON TRUE
ORDER BY monitored_source.name`

// One source's samples of a window as the page draws them, from the raw ones (step 1) or the rolled-up ones of a step ($7).
// The window is cut into buckets of time; each gives its earliest sample, the last one its latest. The times are chosen
// before any data is read. Of the routes only the $8 busiest of the whole window are given, and no statements.
export const SQL_LIST_SERIES = `
WITH windowed AS (
  SELECT
    taken_at,
    id,
    LEAST(
      floor(EXTRACT(EPOCH FROM (taken_at - $3::timestamptz)) * 1000 / $4::numeric)::bigint,
      $5::bigint - 1
    ) AS bucket
  FROM (
    SELECT taken_at, id
    FROM monitor_sample
    WHERE $7::integer = 1
      AND source = $1
      AND kind = $2
    UNION ALL
    SELECT taken_at, 0::bigint AS id
    FROM monitor_rollup
    WHERE step_seconds = $7::integer
      AND source = $1
      AND kind = $2
  ) AS found
  WHERE taken_at >= $3
    AND taken_at <= $6
),
ranked AS (
  SELECT
    taken_at,
    id,
    bucket,
    row_number() OVER (PARTITION BY bucket ORDER BY taken_at ASC, id ASC) AS first_in_bucket,
    row_number() OVER (PARTITION BY bucket ORDER BY taken_at DESC, id DESC) AS last_in_bucket,
    max(bucket) OVER () AS last_bucket
  FROM windowed
),
chosen AS (
  SELECT taken_at, id
  FROM ranked
  WHERE (bucket < last_bucket AND first_in_bucket = 1)
     OR (bucket = last_bucket AND last_in_bucket = 1)
  ORDER BY taken_at ASC
  LIMIT $5
),
loaded AS MATERIALIZED (
  SELECT
    found.taken_at,
    found.id,
    found.data,
    CASE jsonb_typeof(found.data #> '{requests,by_route}')
      WHEN 'array' THEN found.data #> '{requests,by_route}'
    END AS routes
  FROM (
    SELECT
      taken_at,
      id,
      CASE $7::integer
        WHEN 1 THEN (SELECT sample.data FROM monitor_sample AS sample WHERE sample.id = chosen.id)
        ELSE (
          SELECT rollup.data
          FROM monitor_rollup AS rollup
          WHERE rollup.source = $1
            AND rollup.kind = $2
            AND rollup.step_seconds = $7::integer
            AND rollup.taken_at = chosen.taken_at
        )
      END AS data
    FROM chosen
  ) AS found
),
busiest AS MATERIALIZED (
  SELECT ARRAY(
    SELECT item.route ->> 'route'
    FROM loaded
    CROSS JOIN LATERAL jsonb_array_elements(loaded.routes) AS item(route)
    GROUP BY item.route ->> 'route'
    ORDER BY sum((item.route ->> 'count')::numeric) DESC, item.route ->> 'route'
    LIMIT $8
  ) AS names
)
SELECT
  loaded.taken_at,
  CASE
    WHEN loaded.routes IS NULL THEN loaded.data
    ELSE jsonb_set(loaded.data, '{requests,by_route}', COALESCE((
      SELECT jsonb_agg(
        jsonb_build_object('route', item.route -> 'route', 'count', item.route -> 'count', 'p95_ms', item.route -> 'p95_ms')
        ORDER BY item.place
      )
      FROM jsonb_array_elements(loaded.routes) WITH ORDINALITY AS item(route, place)
      WHERE item.route ->> 'route' = ANY (busiest.names)
    ), '[]'::jsonb))
  END - 'statements'::text - 'collector_errors'::text AS data
FROM loaded
CROSS JOIN busiest
ORDER BY loaded.taken_at ASC, loaded.id ASC`

export const SQL_DELETE_OLD_SAMPLES = `
DELETE FROM monitor_sample
WHERE id IN (
  SELECT id
  FROM monitor_sample
  WHERE taken_at < $1
  ORDER BY id
  LIMIT $2
)`

export const SQL_DELETE_OLD_ROLLUPS = `
DELETE FROM monitor_rollup
WHERE (source, kind, step_seconds, taken_at) IN (
  SELECT source, kind, step_seconds, taken_at
  FROM monitor_rollup
  WHERE step_seconds = $3
    AND taken_at < $1
  ORDER BY taken_at
  LIMIT $2
)`

// What was written while the hub's clock was ahead, from one time to another: it is removed before its time comes, when it
// would count as real (storage.mjs, removeWhatIsAhead).
export const SQL_DELETE_SAMPLES_AHEAD = `
DELETE FROM monitor_sample
WHERE taken_at >= $1
  AND taken_at < $2`

export const SQL_DELETE_ROLLUPS_AHEAD = `
DELETE FROM monitor_rollup
WHERE taken_at >= $1
  AND taken_at < $2
  AND step_seconds = $3`

export const SQL_FORGET_SEEN_AHEAD = `
UPDATE monitor_source
SET last_seen = NULL
WHERE last_seen >= $1
  AND last_seen < $2`

// Every source with the start of its last rolled-up sample of one step before a time: what lies after it was made while the
// hub's clock was ahead, and nothing between would be rolled up if it counted.
export const SQL_LIST_LATEST_ROLLUPS = `
SELECT
  monitored_source.name AS source,
  monitored_source.kind,
  (
    SELECT max(rollup.taken_at)
    FROM monitor_rollup AS rollup
    WHERE rollup.source = monitored_source.name
      AND rollup.kind = monitored_source.kind
      AND rollup.step_seconds = $1
      AND rollup.taken_at < $2
  ) AS latest
FROM monitor_source AS monitored_source
ORDER BY monitored_source.name`

export const SQL_LIST_RAW_SAMPLES_BETWEEN = `
SELECT source, kind, taken_at, data
FROM monitor_sample
WHERE source = $1
  AND kind = $2
  AND taken_at >= $3
  AND taken_at < $4
ORDER BY taken_at, id
LIMIT $5`

export const SQL_LIST_ROLLUP_SAMPLES_BETWEEN = `
SELECT source, kind, taken_at, data
FROM monitor_rollup
WHERE source = $1
  AND kind = $2
  AND step_seconds = $6
  AND taken_at >= $3
  AND taken_at < $4
ORDER BY taken_at
LIMIT $5`

// Deletes a source's oldest rollups of one step beyond a number of bytes, counted from the newest.
export const SQL_DELETE_ROLLUPS_BEYOND_SIZE = `
DELETE FROM monitor_rollup
WHERE (source, kind, step_seconds, taken_at) IN (
  SELECT source, kind, step_seconds, taken_at
  FROM (
    SELECT
      source,
      kind,
      step_seconds,
      taken_at,
      sum(pg_column_size(data)) OVER (ORDER BY taken_at DESC) AS bytes_from_newest
    FROM monitor_rollup
    WHERE source = $1
      AND kind = $2
      AND step_seconds = $3
  ) AS counted
  WHERE bytes_from_newest > $4
)`

export const SQL_UPSERT_ROLLUP = `
INSERT INTO monitor_rollup (source, kind, step_seconds, taken_at, data)
VALUES ($1, $2, $3, $4, $5::jsonb)
ON CONFLICT (source, kind, step_seconds, taken_at) DO UPDATE
SET data = EXCLUDED.data
WHERE monitor_rollup.data IS DISTINCT FROM EXCLUDED.data`

// Reads database-wide counters from pg_stat_database; the hit ratio is computed from the two raw block totals.
export const SQL_POSTGRES_DATABASE_STATS = `
SELECT
  COALESCE(sum(xact_commit), 0)::double precision AS commits,
  COALESCE(sum(xact_rollback), 0)::double precision AS rollbacks,
  COALESCE(sum(deadlocks), 0)::double precision AS deadlocks,
  COALESCE(sum(temp_bytes), 0)::double precision AS temp_bytes,
  COALESCE(sum(conflicts), 0)::double precision AS conflicts,
  COALESCE(sum(blks_hit), 0)::double precision AS blocks_hit,
  COALESCE(sum(blks_read), 0)::double precision AS blocks_read
FROM pg_stat_database
WHERE datname IS NOT NULL`

// Reads connection states, waits and ages from pg_stat_activity; it deliberately never selects client SQL text.
export const SQL_POSTGRES_ACTIVITY = `
SELECT
  COALESCE(state, $1) AS state,
  COALESCE(wait_event_type, $2) AS wait_event_type,
  count(*)::integer AS connections,
  (count(*) FILTER (WHERE state = $3))::integer AS idle_in_transaction,
  COALESCE(
    max((EXTRACT(EPOCH FROM (now() - xact_start)))::double precision),
    0
  ) AS oldest_transaction_seconds,
  COALESCE(
    max((EXTRACT(EPOCH FROM (now() - query_start)))::double precision)
      FILTER (WHERE state = $4),
    0
  ) AS longest_statement_seconds
FROM pg_stat_activity
WHERE backend_type = $5
  AND pid <> pg_backend_pid()
GROUP BY state, wait_event_type`

export const SQL_POSTGRES_WAITING_LOCKS = `
SELECT count(*)::integer AS waiting_locks
FROM pg_locks
WHERE NOT granted`

// Reads the oldest frozen transaction age from pg_database; it only touches the catalog, so every report asks it.
export const SQL_POSTGRES_FROZEN_XID_AGE = `
SELECT
  COALESCE(max(age(datfrozenxid)), 0)::double precision AS frozen_xid_age
FROM pg_database
WHERE datallowconn
  AND NOT datistemplate`

// Sums the size of every database from pg_database; this walks their files, so the collector asks it sparingly.
export const SQL_POSTGRES_DATABASE_SIZE = `
SELECT
  COALESCE(sum(pg_database_size(oid)), 0)::double precision AS database_size_bytes
FROM pg_database
WHERE datallowconn
  AND NOT datistemplate`

export const SQL_POSTGRES_RECOVERY = `
SELECT pg_is_in_recovery() AS in_recovery`

export const SQL_POSTGRES_REPLICATION = `
SELECT
  COALESCE(max(EXTRACT(EPOCH FROM replay_lag)), 0)::double precision AS replication_lag_seconds
FROM pg_stat_replication`

export const SQL_POSTGRES_SERVER = `
SELECT
  current_setting($1) AS server_version,
  current_setting($2)::integer AS server_version_number,
  pg_postmaster_start_time() AS postmaster_start_time`

export const SQL_POSTGRES_CHECKPOINTS_OLD = `
SELECT
  checkpoints_timed AS checkpoints_timed,
  checkpoints_req AS checkpoints_requested
FROM pg_stat_bgwriter`

export const SQL_POSTGRES_CHECKPOINTS_NEW = `
SELECT
  num_timed AS checkpoints_timed,
  num_requested AS checkpoints_requested
FROM pg_stat_checkpointer`

export const SQL_PG_STAT_STATEMENTS_AVAILABLE = `
SELECT EXISTS (
  SELECT 1
  FROM pg_extension
  WHERE extname = $1
) AS statements_available`

export const SQL_TOP_STATEMENTS = `
SELECT
  left(btrim(query), $2) AS statement_text,
  calls::double precision AS calls,
  mean_exec_time AS mean_time_ms,
  total_exec_time AS total_time_ms
FROM pg_stat_statements
WHERE btrim(query) ~* $3
ORDER BY total_exec_time DESC
LIMIT $1`

export const SCHEMA_STATEMENTS = Object.freeze([
  SQL_CREATE_SOURCE_TABLE,
  SQL_CREATE_SAMPLE_TABLE,
  SQL_CREATE_SAMPLE_INDEX,
  SQL_CREATE_SAMPLE_TIME_INDEX,
  SQL_CREATE_ROLLUP_TABLE,
  SQL_CREATE_ROLLUP_PRUNE_INDEX,
])
