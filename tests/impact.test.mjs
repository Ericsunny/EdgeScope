import {Impact} from '../web/impact.mjs'
import test from 'node:test'
import assert from 'node:assert/strict'

function sample(i){
  const ns=(i+1)*1e9
  return {modules:i>=4 && i<8?'threads,io':'',observer:{cpu_pct:i<4 ? .3 : .6},
    linux:{thermal:[{celsius:51}],target:{items:[]}},
    camera:{instance:'a',owner:7,recorder:8,now_ns:ns,frame:{
      sent_ns:ns,valid_ns:ns,completed:i*30,accepted:i*15,clients:0,event:0,
      phase:2,health:1,preroll_ready:1,gaps:0,stale:0,encoder_failures:0,
      return_failures:0,failed:0,recovery_count:0,
      result_age:{accept_ns:ns,src_to_accept_ns:5e7}}}}
}
test('matched windows, missing optional data and separate recovery',()=>{
  const c=new Impact()
  const a=Array.from({length:13},(_,i)=>c.step(sample(i)))
  assert.equal(a[4].state,'pending')
  assert.equal(a[6].state,'during')
  assert.equal(a[8].state,'recovering')
  const b=a.at(-1)
  assert.equal(b.state,'complete')
  assert.equal(b.before.hz,15)
  assert.equal(b.during.fps,30)
  assert.equal(b.after.age,50)
  assert.equal(b.delta.cpu,.3)
  assert.equal(b.delta.wait,null)
})
test('no delta across a missing frame, heat, client, error or restart',()=>{
  for(const change of [s=>s.camera.instance='b',s=>s.camera.frame.clients++,
    s=>s.camera.frame.stale++,s=>s.camera.frame=null,s=>s.linux.thermal[0].celsius=77,
    s=>s.camera.frame.sent_ns+=2e9,s=>s.camera.frame.result_age=null,s=>s.shed=true]){
    const c=new Impact()
    let result
    for(let i=0;i<14;i++){
      const s=sample(i)
      if(i===6) change(s)
      result=c.step(s)
    }
    assert.equal(result.state,'invalid')
    assert.equal(result.delta,undefined)
  }
})
