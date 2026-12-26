-- Run on an EdgeScope .pftrace. Counts describe the exported view only.
-- Recompute overlap from the slice timestamps without using hold_count.
CREATE OR REPLACE PERFETTO VIEW edge_results AS
SELECT r.id, r.ts AS ready_ns, r.dur AS lag_ns,
       extract_arg(r.arg_set_id,'debug.epoch') AS epoch,
       extract_arg(r.arg_set_id,'debug.generation') AS generation,
       extract_arg(r.arg_set_id,'debug.serial') AS serial,
       extract_arg(r.arg_set_id,'debug.driver_seq') AS driver,
       extract_arg(r.arg_set_id,'debug.frame_seq') AS frame_seq,
       extract_arg(r.arg_set_id,'debug.stamp_ns') AS stamp_ns,
       extract_arg(r.arg_set_id,'debug.age_ns') AS age_ns,
       extract_arg(r.arg_set_id,'debug.threshold_ns') AS threshold_ns,
       extract_arg(r.arg_set_id,'debug.holders') AS holders
FROM slice r WHERE r.category='edge.result';

-- Use a sweep over endpoints. A QBUF at ready excludes the old frame.
WITH points AS (
  SELECT ts, 1 AS delta, NULL AS rid FROM slice WHERE category='edge.main'
  UNION ALL SELECT ts+dur,-1,NULL FROM slice WHERE category='edge.main'
  UNION ALL SELECT ready_ns,0,id FROM edge_results
), active AS (
  SELECT rid, SUM(delta) OVER (ORDER BY ts RANGE BETWEEN UNBOUNDED PRECEDING AND CURRENT ROW) AS holds
  FROM points
)
SELECT holds>0 AS during_main_hold, COUNT(*) AS results,
       SUM(lag_ns>=threshold_ns) AS tails,
       SUM(age_ns != ready_ns+lag_ns-stamp_ns) AS bad_age
FROM active JOIN edge_results ON id=rid GROUP BY 1;

-- Follow actual Flow endpoints, not the main frame active at ready.
SELECT r.epoch,r.driver,r.frame_seq,r.generation,r.serial,
       source.ts AS source_ns, w.ts AS side_dq_ns, r.ready_ns,
       r.age_ns,r.lag_ns,r.holders AS main_at_ready
FROM edge_results r
JOIN flow b ON b.slice_in=r.id JOIN slice w ON w.id=b.slice_out
JOIN flow a ON a.slice_in=w.id JOIN slice source ON source.id=a.slice_out
WHERE source.category='edge.source' AND w.category='edge.worker'
ORDER BY r.lag_ns DESC, r.id LIMIT 20;

SELECT extract_arg(arg_set_id,'debug.status') AS source_status,
       extract_arg(arg_set_id,'debug.context_only') AS extra_context,
       extract_arg(arg_set_id,'debug.buffer_error') AS buffer_error, COUNT(*) AS frames
FROM slice WHERE category='edge.source' GROUP BY 1,2,3;
SELECT extract_arg(arg_set_id,'debug.reason') AS rejection,COUNT(*) AS packets
FROM slice WHERE category='edge.reject' GROUP BY 1;
