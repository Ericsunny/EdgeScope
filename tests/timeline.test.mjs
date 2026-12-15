import test from 'node:test'
import assert from 'node:assert/strict'
import {analyze,lookup,clocks,elapsed,phase,recovery,ranks,timeline} from '../tools/timeline.mjs'
import {readFileSync} from 'node:fs'
import {join} from 'node:path'

const session={kind:'session',instance:'A',epoch:1,frames:1,clock:'monotonic'}
const tx={kind:'send',connection:0,lo:100,hi:160,source:0,pts_ns:0,ring:0,first:0,count:2,
  rtp90:1,advertised:42,wire_ssrc:0,channel:2,lengths:[20,30],source_ns:1e9,enter_ns:1.001e9,
  take_ns:1.002e9,send_ns:1.003e9,skip:0,evict:0}
const rx={kind:'unit',connection:0,first:65536,packets:[[100,120,65536],[130,160,65537]],
  channel:2,ssrc:0,timestamp:4294967297,complete:true,missing:0,receive_ns:1.01e9,decode_ns:1.02e9}
const both=[session,tx,{...tx,connection:1,source:101},rx,{...rx,connection:1}]
test('timeline joins by connection and byte range even with identical actual SSRC and RTP counters',()=>{
  const a=analyze(both)
  assert.equal(a.matched,2)
  assert.equal(a.clients[1].ssrc_mismatches,1)
  assert.equal(a.clients[1].screen,null)
  assert.equal(lookup(both,1,100).match.frame.source,101)
  assert.equal(lookup(both,0,159).match.frame.source,0)
  assert.equal(lookup(both,0,119).match.sequence,65536)
  for(const x of [99,120,129,160])assert.equal(lookup(both,0,x).match,null)
  assert.equal(lookup(both,2,100).match,null)
  assert.throws(()=>analyze([...both,session]),/multiple sessions/)
})
test('timeline does not infer unknown or ambiguous mappings',()=>{
  for(const e of [[rx],[tx,rx],[session,tx,tx,rx],[session,tx,rx,rx],
    ...['connection','source','lo','ring','pts_ns'].map(k=>[session,{...tx,[k]:null},rx]),
    [session,tx,{...rx,connection:null}],[session,tx,{...rx,complete:false}],
    [session,tx,{...rx,ssrc:12}],[session,{...tx,lengths:[21,30]},rx]]){
    const a=analyze(e)
    assert.equal(a.matched,0)
    assert.equal(a.clients[0].frames[0].source,null)
    assert.equal(a.clients[0].age_ms.p99,null)
  }
})
test('timeline preserves local deltas and suppresses estimates outside clock coverage',()=>{
  const c=clocks([[[0,0,1000000],[0,0,4000000]],[[2e9,2e9,2.001e9]]])
  assert.equal(c.project(3),null)
  assert.equal(c.project(-1),null)
  assert.equal(elapsed(1.0006,c.project(1)),null)
  assert.equal(ranks([elapsed(1.01,c.project(1))]).p99,9.5)
  assert.equal(elapsed(1,clocks([]).project(1)),null)
  const client=analyze([{...session,clock:null},tx,rx]).clients[0]
  assert.equal(client.age_ms.valid,0)
  assert.equal(client.frames[0].decode_ms,10)
  assert.equal(client.frames[0].display_sync_ms,null)
  assert.equal(client.frames[0].send_to_receive_ms,null)
  const race=analyze([session,{...tx,send_ns:1.011e9},rx]).clients[0]
  assert.equal(race.receive_before_send_stamp,1)
  assert.equal(race.stages.send_to_receive_ms.valid,0)
  assert.equal(race.stages.decode_ms.valid,1)
  assert.equal(race.age_ms.p95,20)
})
test('timeline frame and 10 ms quantiles have independent denominators',()=>{
  const z=phase([{t:0,age:2,missing:0},{t:1,age:5,gap:1000,missing:29}],0,1)
  assert.equal(z.frames,1)
  assert.equal(z.age_ms.p95,2)
  assert.equal(z.onscreen_ms.valid,100)
  assert.equal(z.onscreen_ms.p95,942)
  assert.equal(z.longest_hold_ms,1000)
  assert.equal(phase([{t:.1,age:1,missing:0}],0,1).onscreen_ms.valid,1)
  assert.equal(recovery([],0,2,null).recovery_s,null)
  assert.equal(ranks([null,4,3,1,2]).p50,2)
})
const fixture=process.env.EDGESCOPE_TIMELINE_CASE
const read=file=>readFileSync(file,'utf8')
test('v2 controlled camera fixture validates every source, packet and decode',{skip:!fixture},()=>{
  const digest=new Set()
  for(const role of ['alone','dual']){
    const path=join(fixture,role+'.ndjson')
    const r=timeline('--timeline',path,read)
    assert.equal(r.unmatched_sends+r.unmatched_units,0)
    assert.equal(r.clients.length,role==='alone'?1:2)
    if(process.env.EDGESCOPE_EXPECT_SSRC==='1'){
      const sources=new Set()
      for(const c of r.clients){
        assert.equal(c.ssrc_mismatches,0)
        const id=c.frames[0].ssrc
        assert.ok(id>0&&c.frames.every(f=>f.advertised===id&&f.ssrc===id))
        sources.add(id)
      }
      assert.equal(sources.size,r.clients.length)
    }
    for(const c of r.clients){
      assert.equal(c.incomplete,0)
      assert.equal(c.decoded,c.units)
      assert.equal(c.matched,c.unique_source)
      assert.equal(c.age_ms.valid,c.units)
      assert.equal(c.packets,c.units*51)
      assert.equal(c.source_missing,c.evict+c.skip)
      assert.equal(c.endpoint,'decode')
      if(c.connection===0)assert.equal(c.units,210)
      else{
        assert.ok(c.evict>0&&c.gap_ms.max>=1900)
        assert.ok(c.catchup?.recovery_s>0&&c.catchup.recovery_s<2)
      }
      for(const [i,f] of c.frames.entries()){
        assert.equal(f.first,i*51)
        assert.equal(f.timestamp,3000*f.source)
        assert.equal(f.ring,f.source)
        assert.equal(f.pts_ns,Math.ceil(f.source*1e9/30))
        assert.equal(f.channel,2)
        assert.equal(f.hi-f.lo,68459)
        if(i)assert.equal(f.lo,c.frames[i-1].hi)
        else assert.ok(f.lo>0)
        assert.ok(f.hash)
        assert.ok(f.ring_ms>=0&&f.ring_ms!==null&&f.decode_ms!==null)
        digest.add(f.hash)
      }
    }
  }
  assert.equal(digest.size,1)
})
const dual=process.env.EDGESCOPE_DUAL_HISTORY,hol=process.env.EDGESCOPE_HOL_HISTORY
test('legacy measurement imports use raw inputs and explicit RFC 4571 framing',{skip:!dual||!hol},()=>{
  const r=timeline('--timeline-history',dual,read)
  assert.deepEqual([r.normal.in_range,r.weak.in_range,r.weak.range_gaps],[31,2,0])
  assert.deepEqual([r.weak.evict_max,r.weak.skip_max,r.weak.input_source_missing],[497,181,678])
  assert.equal(r.weak.limited.age_ms.p95,5717.775)
  assert.equal(r.weak.limited.onscreen_ms.p99,6773.439)
  assert.equal(r.weak.catchup.recovery_s,1.037)
  const normal=r.normal.limited.stalls.find(s=>s.hold_ms===152.402)
  assert.equal(normal.classification,'display')
  assert.equal(normal.display_sync_ms,127.246)
  const slow=r.weak.limited.stalls.find(s=>s.bytes===157952)
  assert.equal(slow.source_missing,29)
  assert.equal(slow.receive_gap_ms,1074.916)
  assert.equal(slow.classification,'mixed')
  const a=timeline('--timeline-hol',hol,read)
  const reference=JSON.parse(read(join(hol,'hol.json')))
  assert.equal(a.cases.length,reference.length)
  assert.equal(a.matched,62)
  for(const [i,c] of a.cases.entries()){
    const ref=reference[i]
    assert.deepEqual(c.hole,[ref.tcp_hole_lo,ref.tcp_hole_hi])
    assert.equal(c.later_rtp_seq,ref.later_rtp_seq)
    if(ref.later_rtp_seq===null)assert.equal(c.sack_to_app_ms,null)
    else assert.ok(Math.abs(c.sack_to_app_ms-ref.sack_to_app_ms)<=.1)
  }
})
