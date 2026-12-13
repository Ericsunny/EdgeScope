import assert from 'node:assert/strict'
import test from 'node:test'
import {Camera} from '../web/camera.mjs'
import {parse} from '../web/public/stats.mjs'

function raw(day){
  const t=BigInt(day)*86400_000_000_000n+21n
  return '{"schema_version":2,"instance":99,"owner":1,"recorder":2,"now_ns":'+t+
    ',"frame":{"phase":2,"health":1,"serial":1,"completed":10,"accepted":1,"received":4,"generation":2,'+
    '"epoch":1,"reject":[2,1],"stale":1,"busy":0,"event":1,"volume_state":2,"volume_sample_ms":'+t/1000000n+
    ',"sent_ns":'+t+',"complete_ns":'+(t-1n)+',"valid_ns":'+(t-3n)+',"result_age":{"source_ns":'+
    (t-50000005n)+',"ready_ns":'+(t-4n)+',"accept_ns":'+(t-3n)+
    ',"src_to_ready_ns":50000001,"src_to_accept_ns":50000002,"ready_to_accept_ns":1}}}'
}
test('104, 105 and 365 day results retain single-nanosecond boundaries through CSV',()=>{
  for(const day of [104,105,365]){
    const c=new Camera().read(raw(day))
    assert.equal(c.state,'live')
    assert.deepEqual([c.busy,c.recording,c.mismatch,c.volume],[false,true,2,2])
    const {source,ready,accept}=c.result
    assert.equal(BigInt(accept)-BigInt(ready),1n)
    const report=parse('time_utc,session,seq,mono_ms,cpu_pct,age_ms,result_source_ns,result_ready_ns,result_accept_ns\n'+
      '2026-01-01T00:00:00Z,A,1,110,1,50,'+[source,ready,accept].join(','))
    assert.equal(report.timeline[0].lagMs,0.000001)
    assert.equal(report.timeline[0].ageMs,50.000002)
    assert.equal(new Camera().read(raw(day).replace('50000002','50000003')).state,'invalid')
  }
  assert.equal(new Camera().read(raw(300000)).state,'invalid')
})
test('S22 means completed_fps for processing and main_fps for the ISP',()=>{
  const file='time_utc,completed_fps,rate_window_s,main_fps,side_fps,ready_to_accept_ms,cpu_pct,probe_run_ms\n'+
    '2026-01-01T00:00:00Z,28,2,30,29,0.1,12,'
  const r=parse(file)
  assert.equal(r.format,'s22')
  assert.deepEqual([r.metrics.main_fps.mean,r.metrics.isp_main_fps.mean,r.metrics.isp_side_fps.mean,
    r.metrics.lag_ms.mean,r.metrics.probe_run_ms.mean,r.sessions,r.timeline.length],[28,30,29,0.1,null,null,0])
})
