import test from 'node:test'
import assert from 'node:assert/strict'
import {Growth} from '../web/growth.mjs'
import {Relay} from '../web/relay.mjs'

const processItem=(at,count,options={})=>({
  process:{pid:42,start_ticks:options.start??'400',fd:{
    sample_ms:at,count,status:options.status??'ok',types:{dma:options.dma}
  }}
})
function feed() {
  const g=new Growth()
  let time=0
  return (count,options={})=>{
    time+=options.step??5000
    const items=options.empty?[]:[processItem(options.at??time,count,options)]
    return g.update(options.session??'one',{items},time)
  }
}

test('warmup, jumps, oscillation, gaps, repeated and clipped counts cannot raise a leak hint',()=>{
  const run=feed()
  for(const n of [1,99,10,11,12,13,14,15]) assert.deepEqual(run(n),[])
  for(let i=0;i<4;i++) assert.deepEqual(run(30,{at:40000,step:1000}),[])
  assert.deepEqual(run(99,{status:'truncated'}),[])
  for(const n of [8,9,10,11,12,13]) assert.deepEqual(run(n),[])
  assert.deepEqual(run(14,{step:10000}),[])
  for(const n of [14,14,99,99,99,99,99,99,3,6,5,7,6,11,6,12]) assert.deepEqual(run(n),[])
})

test('sustained growth requires two independent recovery points, never a missing value',()=>{
  const run=feed()
  for(let i=0;i<8;i++) assert.deepEqual(run(i),[])
  assert.deepEqual(run(8),[{pid:42,start:'400',metric:'fd',base:2,since:15000,
    raised:45000,current:8,unconfirmed:false}])
  assert.equal(run(1).length,1)
  assert.equal(run(null,{empty:true})[0].unconfirmed,true)
  assert.equal(run(null,{status:'denied'})[0].current,null)
  assert.equal(run(2).length,1)
  assert.equal(run(2,{step:1000,at:65000}).length,1)
  assert.deepEqual(run(1),[])
})

test('DMA trends require complete metadata and reset on relay session or PID change',()=>{
  for(const event of [{start:'401'},{session:'two'}]) {
    const run=feed()
    let warnings
    for(let i=0;i<9;i++) warnings=run(100,{dma:{complete:true,objects:i,bytes:262144*i}})
    assert.deepEqual(warnings.map(w=>w.metric),['objects','bytes'])
    assert.ok(run(100,{dma:{complete:false,objects:0,bytes:0}}).every(w=>w.unconfirmed))
    assert.deepEqual(run(0,event),[])
  }
})

test('relay publishes growth hints for compact streams without mutating history',()=>{
  const r=new Relay({compact:true})
  for(let i=1;i<=9;i++){
    const at=i*5000
    const packet={schema:'edgescope/1',seq:i,mono_ms:at,...(i===1?{host:{}}:{host_ref:1}),
      linux:{memory:{},thermal:[],network:[],disks:[],cores:[],target:{items:[processItem(at,i)]}},rockchip:null}
    r.sample(JSON.stringify(packet),'one')
  }
  assert.equal(r.latest.linux.target.growth[0].metric,'fd')
  assert.ok(r.history.every(p=>!p.growth))
  r.stop()
})
