import test from 'node:test'
import assert from 'node:assert/strict'
import {readFileSync} from 'node:fs'
import {parse,compare} from '../web/public/stats.mjs'
const src=readFileSync('examples/control.ndjson','utf8')
test('non-camera telemetry, event count, loss, clock, session, type and units',()=>{
  const d=parse(src)
  assert.equal(d.metrics['app.light'].mean,10)
  assert.equal(d.metrics['app.manual'].mean,1)
  for(const [a,b] of [['trial-1','other'],['monotonic','wall'],['"seq":2','"seq":3'],
      ['2000000','9'],['gauge','random'],['"lost":0','"lost":1'],['command-1','bad id']])
    assert.throws(()=>parse(src.replace(a,b)))
  assert.throws(()=>compare(d,parse(src.replaceAll('lux','volts'))))
  assert.throws(()=>parse(src.replace('12,','-1,').replaceAll('gauge','counter')))
})
