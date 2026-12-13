import test from 'node:test'
import assert from 'node:assert/strict'
import {readFileSync} from 'node:fs'
import {parse} from '../web/public/stats.mjs'
const csv=readFileSync('examples/frames.csv','utf8')
test('exact completion deltas, no bridging gaps or epoch changes',()=>{
  const a=parse(csv)
  assert.equal(a.timeline[1].interval_ms,42.390962)
  assert.equal(a.timeline[1].process_ms,19.132835)
  assert.equal(a.metrics.interval_ms.n,2)
  assert.equal(parse(csv.replace('2807,','2817,')).metrics.interval_ms.n,0)
  assert.equal(parse(csv.replace('1,2806,','2,2806,')).metrics.interval_ms.n,1)
  assert.throws(()=>parse(csv.replace('25759801354742','1')))
  assert.throws(()=>parse(csv.replace('2805,','2804,')))
})

import {FrameWatch,incidents} from '../web/public/stats.mjs'
test('incident tail, boundary, burst cap and overlap',()=>{
  const [w]=incidents(parse(csv),40)
  assert.deepEqual([w.first,w.frames.length,w.stop],[2805,3,'eof'])
  const d=new FrameWatch(3,1,2)
  const push=(seq,t=1)=>d.push({epoch:2,seq,interval_ms:t})
  push(1);push(2,4);push(3,5);push(4)
  const [b]=push(5)
  assert.deepEqual(b.triggers,[2,3])
  assert.equal(b.frames.length,5)
  push(6,6)
  assert.equal(push(9)[0].stop,'boundary')
  const x=new FrameWatch(1,0,1)
  let out
  for(let i=0;i<1024;i++)out=x.push({epoch:1,seq:i,interval_ms:2})
  assert.equal(out[0].stop,'capacity')
  assert.throws(()=>new FrameWatch(0))
})
