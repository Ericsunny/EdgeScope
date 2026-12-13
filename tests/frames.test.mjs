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
