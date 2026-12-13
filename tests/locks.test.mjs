import test from 'node:test'
import assert from 'node:assert/strict'
import {parse} from '../web/public/stats.mjs'
const a={schema:'edgescope/lock/1',tid:1,lock:'4',request:'1',acquired:'2',release:'5000000'}
const b={...a,tid:2,request:'4000000',acquired:'6000000',release:'7000000'}
const end={schema:'edgescope/lock-end/1',pid:1,count:2,lost:0}
const read=(...r)=>parse(r.map(x=>JSON.stringify(x)).join('\n'))
test('mutex evidence requires an overlapping owner and intact trace',()=>{
  const x=read(b,a,end)
  assert.deepEqual(x.timeline.map(t=>t.previousOwner),[null,1])
  assert.equal(x.timeline[1].wait_ms,2)
  assert.equal(x.timeline[1].hold_ms,1)
  assert.equal(read(a,{...b,lock:'9'},end).timeline[1].previousOwner,null)
  assert.throws(()=>read(a,b,{...end,lost:1}))
  assert.throws(()=>read(a,b))
  assert.throws(()=>read(a,{...b,acquired:'4999999'},end))
})
