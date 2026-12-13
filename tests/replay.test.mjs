import test from 'node:test'
import assert from 'node:assert/strict'
import {readFileSync} from 'node:fs'
import {parse,replay} from '../web/public/stats.mjs'
const truth=JSON.parse(readFileSync('examples/labels.json'))
const d=parse(readFileSync('examples/deliveries.ndjson','utf8'))
test('verified deliveries match once, overlapping labels, false positives and misses',()=>{
  const out=replay(truth,d)
  assert.deepEqual(out.matched.map(x=>x.label),['b','a'])
  assert.deepEqual([out.missed,out.extra,out.unverified],[['c'],['file3'],['file2']])
  assert.equal(out.recall,2/3)
  assert.equal(replay({...truth,labels:[]},d).recall,null)
  for(const patch of [{session:'x'},{complete:false},{labels:truth.labels.concat(truth.labels)}])
    assert.throws(()=>replay({...truth,...patch},d))
  assert.throws(()=>replay(truth,{...d,timeline:d.timeline.concat(d.timeline)}))
})
test('phase split does not manufacture ground truth',()=>{
  const d=parse('seq,offset_ms,phase,hit,score,streak,pre_seq,decision0,decision1\n5,3333,1,1,0.8,3,1,0,1')
  assert.deepEqual(d.tracks.map(t=>t.opens),[[],[5]])
  assert.equal(d.recall,undefined)
})
