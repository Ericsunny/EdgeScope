import {previewTrial} from '../tools/preview.mjs'
import assert from 'node:assert/strict'
import test from 'node:test'

const trial=({queue=120000,stall=true,release=60,bad=0,peak=5000}={})=>{
  const normal={mode:'PLAY',fd:9,send_bytes:0}
  const slow={...normal,fd:5,send_bytes:queue,lag_ms:400}
  const samples=Array.from({length:150},(_,seq)=>({
    seq,slow:stall?5:-1,start_ns:String(seq*33333333+1),push_ns:50,ring:peak,
    diagnostics:{clients:stall&&seq<release?[normal,slow]:[normal]}
  }))
  samples.push({end:true,markers:91,bad_step:bad,first_tick:0,last_tick:270000})
  return samples.map(x=>JSON.stringify(x)).join('\n')
}
const md5=['#tb 0: 1/90000',...Array.from({length:91},(_,i)=>
  [0,0,Math.max(0,i-1)*3000,0,384,'d'.repeat(32)].join(','))].join('\n')

test('pressure and retirement must be observed in the same trial as continuous RTP',()=>{
  for(const stall of [true,false]){
    const r=previewTrial(trial({stall}),md5)
    assert.equal(r.isolated,true)
    assert.equal(r.firstPtsDelta,0)
    assert.equal(r.steadySteps,89)
    assert.equal(r.retired,stall)
  }
  for(const patch of [{queue:0},{bad:1},{peak:2100000},{release:150}])
    assert.equal(previewTrial(trial(patch),md5).isolated,false)
  assert.equal(previewTrial(trial(),md5.replace(',6000,',',3000,')).isolated,false)
  assert.throws(()=>previewTrial(trial().split('\n').slice(1).join('\n'),md5))
})
