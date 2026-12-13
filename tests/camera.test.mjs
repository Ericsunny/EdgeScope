import {Camera} from '../web/camera.mjs'
import {profiles} from '../web/relay.mjs'
import assert from 'node:assert/strict'
import test from 'node:test'

const record=(i,patch={})=>{
  const ns=10e9+i*1e9
  return JSON.stringify({schema_version:2,instance:'18446744073709551615',owner:7,recorder:9,
    now_ns:ns,frame:{serial:i,phase:2,sent_ns:ns,complete_ns:ns-10,epoch:1,generation:1,completed:30*i,
      accepted:15*i,received:15*i+1,stale:1,reject:[0,1],health:1,valid_ns:ns-1e6,free_mb:100,
      volume_sample_ms:ns/1e6,preroll_ready:1,queue_bytes:0,clients:0,
      result_age:{source_ns:ns-51e6,ready_ns:ns-2e6,accept_ns:ns-1e6,
        src_to_ready_ns:49e6,ready_to_accept_ns:1e6,src_to_accept_ns:50e6},...patch}})
    .replace('"18446744073709551615"','18446744073709551615')
}
test('v2 snapshots keep uint64 identity, result age, valid zero and reset boundaries',()=>{
  const c=new Camera()
  assert.equal(c.read(record(1)).hz,null)
  const x=c.read(record(2))
  assert.equal(x.key,'18446744073709551615/9/1/1')
  assert.deepEqual([x.fps,x.hz,x.age,x.ready,x.lag,x.preroll,x.queue,x.clients,x.free],
    [30,15,50,49,1,true,0,0,100])
  assert.equal(c.read(record(3,{generation:2})).fps,null)
  assert.equal(c.read(record(4,{generation:2,accepted:1})).hz,null)
  assert.equal(c.read(record(8)).fps,null)
  assert.equal(c.read(record(9,{health:0})).age,null)
  assert.equal(c.read(record(24,{volume_sample_ms:1})).free,null)
})

test('native input uses just one command and one target',()=>{
  const d={id:'a',label:'a',ssh:'host',binary:'/opt/scope',camera:'native'}
  assert.throws(()=>profiles({devices:[d]}))
  const p=profiles({devices:[{...d,target:{unit:'demo.service'}}]}).get('a')
  assert.equal(p.camera,undefined)
  assert.equal(p.run.at(-1),'exec nice -n 10 /opt/scope --pipe --unit demo.service --camera')
})
test('expired and malformed results never revive the previous live value',()=>{
  const c=new Camera()
  c.read(record(1),100)
  assert.equal(c.current(3000,12000).state,'stalled')
  assert.equal(c.read(record(2,{phase:1})).state,'stalled')
  assert.equal(c.read(record(3,{received:1})).state,'invalid')
  assert.equal(c.read(record(4,{result_age:{}})).state,'invalid')
  assert.equal(c.read('{"unavailable":true}').state,'waiting')
  assert.equal(c.read('bad').state,'invalid')
  assert.equal(c.read(record(5)).hz,null)
})
test('camera profiles accept fixed monitor modes only',()=>{
  const profile=camera=>profiles({devices:[{id:'test',label:'test',binary:'/opt/scope',ssh:'host',camera}]}).get('test')
  assert.equal(profile(undefined).camera,undefined)
  assert.match(profile({binary:'/opt/read'}).camera.at(-1),/ --dashboard$/)
  assert.match(profile({binary:'/opt/read',supervisor:9}).camera.at(-1),/ --supervisor 9$/)
  assert.throws(()=>profile({binary:'/opt/read;ls'}))
  assert.throws(()=>profile({binary:'/opt/read',supervisor:'1'}))
})

test('native client and writer detail never crosses generation or session gaps',()=>{
  const c=new Camera()
  function read(seq,generation,bytes,patch={}){
    const row=JSON.parse(record(seq,patch).replace(/"instance":(\d+)/,'"instance":"$1"'))
    row.diagnostics={clients:[{fd:7,mode:'PLAY',send_bytes:8192,lag_ms:333.3,skip:2,evict:0}],
      writer:{generation,phase:1,in:bytes,done:0,oldest_ms:48,observer:{count:1,reclaim_ms:5}}}
    return c.read(JSON.stringify(row)).diagnostic
  }
  const key='16000000000000001'
  assert.equal(read(1,key,128).writer.in_Bps,null)
  const d=read(2,key,640)
  assert.deepEqual([d.clients[0].send,d.writer.in_Bps,d.writer.done_Bps,d.writer.observer.reclaim_ms],[8192,512,0,5])
  assert.equal(read(3,key,2).writer.in_Bps,null)
  assert.equal(read(4,'16000000000000002',728).writer.in_Bps,null)
  assert.equal(read(5,'16000000000000002',800,{epoch:2}).writer.in_Bps,null)
  assert.equal(read(12,key,1024).writer.in_Bps,null)
  assert.equal(c.read(record(13)).diagnostic,null)
})
