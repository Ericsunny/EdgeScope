import {test} from 'node:test'
import assert from 'node:assert/strict'
import {Camera,storageAlert} from '../web/camera.mjs'
import {parse} from '../web/public/stats.mjs'

const now=365n*86400n*1000000000n+17n
const base={schema_version:4,now_ns:now,audited_ns:now-1n,invalid_receipts:0,
  invalid_media:0,failed_receipts:0,holds:0,orphans:0,conflicts:0}
const check=(data={},volume=1,last=null)=>storageAlert({...base,...data},volume,last)

test('archive alerts are snapshots, do not repeat, and only clear with fresh evidence',()=>{
  const input={invalid_receipts:15,orphans:18}
  const raised=check(input)
  assert.deepEqual([raised.level,raised.change,raised.receipts,raised.orphans],
    ['critical','raised',15,18])
  const same=check(input,1,raised)
  assert.equal(same.change,null)
  assert.equal(check({audited_ns:now-130000000000n}).state,'fresh')
  const stale=check({...input,audited_ns:now-130000000001n},1,same)
  assert.deepEqual([stale.state,stale.level,stale.change,stale.open,stale.orphans,stale.receipts],
    ['expired','unknown',null,true,null,null])
  const clean=check({},1,stale)
  assert.deepEqual([clean.level,clean.open,clean.change],['clear',false,'cleared'])
  assert.equal(check({},1,clean).change,null)
})

test('bad media, failures, conflicts, holds and recording volume are separate risks',()=>{
  for(const key of ['invalid_media','failed_receipts','holds','invalid_receipts'])
    assert.equal(check({[key]:1}).level,'critical')
  for(const key of ['orphans','conflicts'])assert.equal(check({[key]:1}).level,'warning')
  assert.equal(check({},2).level,'warning')
  assert.equal(check({},3).level,'critical')
  assert.equal(check({},null).level,'unknown')
  for(const patch of [{audited_ns:0n},{audited_ns:now+1n},{holds:-1},
    {conflicts:null},{invalid_receipts:Number.MAX_SAFE_INTEGER+1},{schema_version:2},{schema_version:3}])
    assert.equal(check(patch).level,'unknown')
  assert.equal(check({schema_version:3,orphans:1}).level,'warning')
  assert.equal(check({schema_version:2},3).level,'critical')
})

test('v4 callback expires, resets on disconnect and keeps nanoseconds exact',()=>{
  const c=new Camera()
  const record={...base,instance:'12',owner:10,recorder:11,invalid_receipts:1,
    frame:{serial:1,phase:2,sent_ns:now,complete_ns:now,epoch:1,generation:2,completed:4,
      received:2,accepted:2,stale:0,reject:[0,0],volume_sample_ms:Number(now/1000000n),volume_state:1}}
  const encoded=JSON.stringify(record,(_,v)=>typeof v==='bigint'?String(v):v)
  assert.equal(c.read(encoded,0).storage.change,'raised')
  assert.equal(c.current(2001,Number(now)/1e6).state,'stalled')
  assert.equal(c.read(encoded,3000).storage.change,'raised')
  assert.equal(c.read('{"unavailable":true}').storage,undefined)
})

test('storage CSV preserves unknowns separately from measured zero',()=>{
  const csv='time_utc,session,seq,mono_ms,cpu_pct,storage_level,invalid_receipts,orphan_groups\n'+
    '2026-01-01T00:00:00Z,x,1,1,2,2,15,18\n'+
    '2026-01-01T00:00:01Z,x,2,2,3,,,\n'+
    '2026-01-01T00:00:02Z,x,3,3,4,0,0,0'
  const result=parse(csv)
  assert.deepEqual([result.metrics.storage_level.n,result.metrics.storage_level.missing,
    result.metrics.storage_level.max,result.metrics.invalid_receipts.mean,
    result.metrics.orphan_groups.mean],[2,1,2,7.5,9])
})
