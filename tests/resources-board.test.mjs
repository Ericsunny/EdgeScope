import {readFileSync} from 'node:fs'
import test from 'node:test'
import assert from 'node:assert/strict'

// Recompute the published experiment. This does not execute a board test.
const result=JSON.parse(readFileSync(new URL('../docs/resources-board.json',import.meta.url)))
const sum=(items,key)=>items.reduce((total,x)=>total+x[key],0)
const p95=values=>[...values].sort((a,b)=>a-b)[Math.ceil(.95*values.length)-1]

for(const profile of ['camera','basic']) {
  test('P28 recorded '+profile+' ABBA observations fit the specified budget',()=>{
    const legs=result[profile]
    assert.equal(legs.map(l=>l.build).join(''),'ABBA')
    assert.equal(result.hz,100)
    for(const leg of legs) {
      assert.equal(leg.samples,15)
      assert.ok(leg.span_ms>=14000 && leg.span_ms<=14500)
      assert.ok(leg.seconds>=12 && leg.seconds<13)
      assert.ok(Number.isInteger(leg.ticks) && leg.ticks>0)
      assert.ok(leg.hwm_kib>0 && leg.bytes>0)
      assert.equal(leg.v4,profile==='camera'?15:0)
      assert.equal(leg.offsets_ms.length,leg.v4)
      assert.ok(leg.offsets_ms.every(n=>Number.isFinite(n)&&n>=0))
    }
    for(const build of ['A','B']) {
      const runs=legs.filter(l=>l.build===build)
      const cpu=100*sum(runs,'ticks')/result.hz/sum(runs,'seconds')
      const hwm=Math.max(...runs.map(l=>l.hwm_kib))
      const bytes=Math.round(sum(runs,'bytes')/sum(runs,'samples'))
      const offsets=runs.flatMap(l=>l.offsets_ms)
      const offset=offsets.length?p95(offsets):null
      console.log(profile,build,{cpu,hwm,bytes,p95:offset})
      if(build==='B') {
        assert.ok(cpu<=(profile==='camera'?1.5:1))
        assert.ok(hwm<=5120)
        if(profile==='camera') assert.ok(offset<60)
      }
    }
  })
}

test('P28 observed service continuity across the comparison',()=>{
  const h=result.health
  assert.ok(h.seconds>120 && h.same_instance && h.ready && h.preroll)
  assert.ok(h.completed/h.seconds>=29.5 && h.accepted/h.seconds>=14.5)
  for(const key of ['gaps','stale','encoder_failures','return_failures','restarts'])
    assert.equal(h[key],0)
})
