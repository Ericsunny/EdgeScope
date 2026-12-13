import test from 'node:test'
import assert from 'node:assert/strict'
import {topology} from '../tools/topology.mjs'
const source=`Device topology
- entity 1: sensor (1 pad, 1 link)
 pad0: Source
 [fmt:SRGGB10_1X10/1920x1080 field:none]
 -> "receiver":0 [ENABLED,IMMUTABLE]
- entity 6: receiver (1 pad, 1 link)
 pad0: Sink
 <- "sensor":0 [ENABLED]`
test('media links are deduplicated, directed and checked against the declared pads',()=>{
  const g=topology(source)
  assert.equal(g.entities[0].pads[0].format,'SRGGB10_1X10/1920x1080')
  assert.equal(g.links.length,1)
  assert.equal(g.enabled,1)
  assert.equal(topology(source.replaceAll('ENABLED','')).enabled,0)
  for(const s of ['empty',source.replace('Sink','Source'),source.replace('1 link','2 links'),
     source.replace('ENABLED',''),source.replace('receiver":0','receiver":2')])
    assert.throws(()=>topology(s))
})
