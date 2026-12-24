import test from 'node:test'
import assert from 'node:assert/strict'
import { EventEmitter, once } from 'node:events'
import { PassThrough } from 'node:stream'
import { request } from 'node:http'
import { readFileSync } from 'node:fs'
import { setTimeout as wait } from 'node:timers/promises'
import { profiles, point, Relay, modules, localAgentPath } from './relay.mjs'
import { createMonitor, port, createBookmark, bookmarkPort } from './server.mjs'

test('local agent path honors EDGESCOPE_AGENT_PATH, then in-tree, then packaged bin',()=>{
  assert.equal(localAgentPath({EDGESCOPE_AGENT_PATH:'/opt/es/edgescope'},()=>false),'/opt/es/edgescope')
  assert.match(localAgentPath({},()=>true),/\/build\/edgescope$/)
  assert.match(localAgentPath({},p=>p.endsWith('/bin/edgescope')),/\/bin\/edgescope$/)
  assert.match(localAgentPath({},()=>false),/\/build\/edgescope$/)
})

test('camera details are automatic by default and can be forced on native sources',()=>{
  const base={id:'c',label:'Camera',ssh:'test-board',binary:'/opt/edgescope',target:{pid:21},camera:'native'}
  const run=o=>profiles({devices:[{...base,...o}]}).get('c').run.at(-1)
  assert.doesNotMatch(run({}),/--camera-detail/)
  assert.match(run({cameraDetail:true}),/--camera --camera-detail/)
  assert.throws(()=>run({cameraDetail:1}),/cameraDetail/)
  assert.throws(()=>run({cameraDetail:true,camera:undefined}),/cameraDetail/)
})

test('TCP detail is opt-in, scoped to this sample and strips socket metadata',()=>{
  assert.throws(()=>make({...device,modules:['tcp']}))
  const profile=make({...device,modules:['tcp'],target:{pid:7}}).get('test')
  const r=new Relay(profile,child)
  const send=(n,modules='tcp',offset=0)=>{
    const input=sample(n)
    const tcp={schema:'edgescope-tcp/1',status:'ok',mono_ms:input.mono_ms+offset,items:[
      {id:1,state:'ok',family:'IPv4',source:'proc+inet_diag',send_bytes:0,client_index:0,
       retrans_delta:5,retrans_s:2.5,peer:'private',inode:123},
      {id:2,state:'unsupported',family:'IPv6',source:'proc',send_bytes:4500,rtt_ms:null}
    ]}
    r.sample(JSON.stringify({...input,modules,tcp}),'test')
    assert.equal(r.latest.tcp,undefined)
    return r.history.at(-1).tcp
  }
  try {
    assert.equal(send(1),undefined)
    r.selection=['tcp']
    const entry=send(2)
    assert.equal(entry.items[0].send_bytes,0)
    assert.equal(entry.items[0].retrans_s,2.5)
    assert.equal(entry.items[0].peer,undefined)
    assert.equal(entry.items[0].inode,undefined)
    assert.equal(entry.items[1].rtt_ms,null)
    assert.equal(send(3,'tcp',1),undefined)
    assert.equal(send(4,''),undefined)
    assert.equal(r.selection,null)
  } finally { r.stop() }
})

test('fdDetail is a targeted opt-in',()=>{
  const run=o=>profiles({devices:[{...device,target:{pid:2},...o}]}).get('test').run.at(-1)
  assert.doesNotMatch(run({}),/--fd-detail/)
  assert.match(run({fdDetail:true}),/--fd-detail/)
  assert.throws(()=>run({fdDetail:1}),/fdDetail/)
  assert.throws(()=>run({fdDetail:true,target:undefined}),/fdDetail/)
})

test('taskDetail is a targeted opt-in',()=>{
  const run=o=>profiles({devices:[{...device,target:{pid:2},...o}]}).get('test').run.at(-1)
  assert.doesNotMatch(run({}),/--task-detail/)
  assert.match(run({taskDetail:true}),/--task-detail/)
  assert.throws(()=>run({taskDetail:1}),/taskDetail/)
  assert.throws(()=>run({taskDetail:true,target:undefined}),/taskDetail/)
})

test('pss is a targeted opt-in',()=>{
  const run=o=>profiles({devices:[{...device,target:{pid:2},...o}]}).get('test').run.at(-1)
  assert.doesNotMatch(run({}),/--pss/)
  assert.match(run({pss:true}),/--pss/)
  assert.throws(()=>run({pss:1}),/pss/)
  assert.throws(()=>run({pss:true,target:undefined}),/pss/)
})

test('GPU utilisation is a per-profile opt-in',()=>{
  const opts={id:'board',label:'Board',local:true,binary:'/bin/edgescope'}
  const run=o=>profiles({devices:[{...opts,...o}]}).get('board').run
  assert.ok(!run({}).includes('--gpu-busy'))
  assert.ok(run({gpuBusy:true}).includes('--gpu-busy'))
  assert.throws(()=>run({gpuBusy:'false'}),/gpuBusy/)
})

const device={id:'test', label:'Example', ssh:'example', binary:'/opt/edgescope'}
const make=d=>profiles({devices:[d]})
const profile=make(device).get('test')
function sample(seq=1) {
  return {schema:'edgescope/1',seq,mono_ms:seq*1000,host:{arch:'fixture'},
    linux:{cpu_pct:seq===1?null:12,memory:{MemTotal_kib:1000,MemAvailable_kib:250},
      cores:[],thermal:[],disks:[],network:[],target:{items:[]}},rockchip:null}
}
test('compact host is scoped to one feed and restored before forwarding',()=>{
  assert.throws(()=>make({...device,compact:'yes'}),/compact/)
  const p=make({...device,compact:true}).get('test')
  assert.match(p.run.at(-1),/--pipe --compact/)
  const r=new Relay(p)
  const compact=seq=>JSON.stringify({...sample(seq),host:undefined,host_ref:1})
  assert.throws(()=>r.sample(compact(2),'one'),/reference/)
  r.sample(JSON.stringify(sample()),'one')
  r.sample(compact(2),'one')
  assert.deepEqual(r.latest.host,sample().host)
  assert.ok(!('host_ref' in r.latest))
  assert.throws(()=>r.sample(compact(3),'reconnected'),/reference/)
  assert.throws(()=>r.sample(JSON.stringify({...sample(3),host_ref:1}),'one'),/reference/)
  const full=new Relay(profile)
  full.sample(JSON.stringify(sample()),'one')
  assert.throws(()=>full.sample(compact(2),'one'),/reference/)
  r.stop()
  assert.throws(()=>r.sample(compact(3),'one'),/reference/)
})

function child(){
  const p=Object.assign(new EventEmitter(),{exitCode:null,kill(){p.exitCode=0}})
  for (const k of ['stdin','stdout','stderr']) p[k]=new PassThrough()
  p.stdin.once('finish',()=>{p.exitCode=0;p.emit('close')})
  return p
}
function client(){
  return Object.assign(new EventEmitter(),{frames:[],writableLength:0,write(s){this.frames.push(s)}})
}

test('a stalled compact subscriber cannot block a second viewer or start another reader',()=>{
  const p=make({...device,compact:true}).get('test')
  const started=[]
  const r=new Relay(p,()=>{const c=child();started.push(c);return c})
  const slow=client(),normal=client()
  slow.destroy=()=>slow.emit('close')
  try {
    r.join(slow)
    r.join(normal)
    const send=s=>started[0].stdout.write(JSON.stringify(s)+'\n')
    send(sample())
    slow.writableLength=512*1024+1
    const previous=slow.frames.length
    send({...sample(2),host:undefined,host_ref:1})
    assert.equal(started.length,1)
    assert.equal(r.clients.size,1)
    assert.equal(slow.frames.length,previous)
    assert.equal(r.state,'live')
    assert.match(normal.frames.at(-1),/"host":/)
    assert.doesNotMatch(normal.frames.at(-1),/host_ref/)
    assert.equal(r.history.at(-1).seq,2)
  } finally { r.stop() }
})

test('profiles are fixed local selections, with safe remote command arguments',()=>{
  const selected = make({...device,target:{unit:'demo.service'}}).get('test')
  assert.equal(selected.run.at(-1),'exec nice -n 10 /opt/edgescope --pipe --unit demo.service')
  assert(profile.run.includes('StrictHostKeyChecking=yes'))
  for (const change of [{id:'a/b'},{ssh:'-v'},{ssh:'dev ice'},{binary:'relative/agent'},
    {target:{pid:-1}},{target:{tid:'1'}},{target:{name:'bad;name'}},{target:{unit:'../a.service'}},
    {target:{pid:1,tid:1}},{binary:'/tmp/app\nid'},{local:true}])
    assert.throws(()=>make({...device,...change}))
  assert.throws(()=>profiles({devices:[device,device]}))
})

test('camera failure does not interrupt generic samples or multiply readers',()=>{
  const children=[]
  const p=make({...device,camera:{binary:'/opt/monitor'}}).get('test')
  const relay=new Relay(p,()=>{const c=child();children.push(c);return c})
  try {
    relay.join(client())
    relay.join(client())
    assert.equal(children.length,2)
    children[1].stdout.write('malformed\n')
    children[0].stdout.write(JSON.stringify(sample())+'\n')
    assert.equal(relay.history.at(-1).camera.state,'invalid')
    children[1].emit('close')
    children[0].stdout.write(JSON.stringify(sample(2))+'\n')
    assert.equal(relay.history.at(-1).camera.state,'offline')
    assert.equal(relay.history.at(-1).cpu,12)
    assert.equal(relay.state,'live')
  } finally {relay.stop()}
  assert(children.every(x=>x.stdin.writableEnded))
})

test('native agent streams through a local relay and exits on EOF',
    {skip:process.platform!=='linux',timeout:10000},async()=>{
  const p=make({id:'linux',label:'Linux',local:true}).get('linux')
  const r=new Relay(p,undefined,{idle:20,retry:5000})
  const sub=client()
  try {
    r.join(sub)
    const child=r.child
    const done=once(child,'close')
    for (let n=0;n<100 && r.history.length<2 && r.state!=='offline';++n) await wait(50)
    assert.equal(r.state,'live')
    assert(r.history.length>=2)
    assert.equal(r.history[0].cpu,null)
    assert(r.history[1].mono>r.history[0].mono)
    sub.emit('close')
    assert.deepEqual(await done,[0,null])
    assert.equal(r.child,null)
  } finally {r.stop()}
})
test('rates keep missing samples distinct from zero, with peak across available cores',()=>{
  const s=sample()
  let p=point(s,0,'a')
  assert.deepEqual([p.cpu,p.ram,p.npu,p.temp,p.rx],[null,75,null,null,null])
  s.rockchip={npu:[{pct:0},{pct:13}],clocks:[],isp:[]}
  s.linux.thermal=[{celsius:24.5},{celsius:28}]
  s.linux.network=[{name:'lo',rx_Bps:999},{name:'eth0',rx_Bps:0}]
  p=point(s,0,'a')
  assert.deepEqual([p.npu,p.temp,p.rx],[13,28,0])
  s.linux.disks=[{read_Bps:2048,write_Bps:0}]
  assert.equal(point(s,0,'a').reads,2)
  s.linux.disks.push({read_Bps:2048,write_Bps:0})
  assert.equal(point(s,0,'a').reads,null)
  assert.throws(()=>point({...s,schema:'unknown'}))
})
test('one collector per profile, UTF-8 chunking, reconnect and last-tab release',async()=>{
  const started=[]
  const r=new Relay(profile,()=>{const p=child();started.push(p);return p},{retry:10,idle:15})
  const a=client(),b=client()
  try {
    r.join(a)
    r.join(b)
    assert.equal(started.length,1)
    const line=Buffer.from(JSON.stringify({...sample(),note:'采样'})+'\n')
    const i=line.indexOf('采样')+1
    started[0].stdout.write(line.subarray(0,i))
    assert.equal(r.history.length,0)
    started[0].stdout.write(line.subarray(i))
    assert.equal(r.latest.note,'采样')
    a.emit('close')
    assert(!started[0].stdin.writableEnded)
    started[0].stdout.write('{"corrupt"}\n')
    assert.equal(r.state,'offline')
    assert.equal(r.latest,null)
    assert.match(b.frames.at(-1),/offline/)
    await wait(35)
    assert.equal(started.length,2)
    started[1].stdout.write(JSON.stringify(sample())+'\n')
    assert.equal(r.state,'live')
    assert.notEqual(r.history[0].session,r.history[1].session)
    started[0].stdout.write(line)
    assert.equal(r.history.length,2)
    b.emit('close')
    await wait(35)
    assert(started[1].stdin.writableEnded)
    assert.equal(r.child,null)
  } finally {r.stop()}
})
test('silent collector goes offline and bounded history expires',async()=>{
  const r=new Relay(profile,child,{first:15,retry:500})
  try {
    r.join(client())
    await wait(40)
    assert.equal(r.state,'offline')
    const now=Date.now()
    r.history=Array.from({length:1000},(_,i)=>({at:now-1000+i}))
    r.prune(now)
    assert.equal(r.history.length,901)
    r.prune(now+900001)
    assert.equal(r.history.length,0)
  } finally {r.stop()}
})
test('HTTP is read only, keeps profile paths private and rejects unknown hosts and routes',async()=>{
  const server=createMonitor(make(device))
  server.listen(0,'127.0.0.1')
  await once(server,'listening')
  const get=(path,headers={},method='GET')=>new Promise((resolve,reject)=>{
    request({hostname:'127.0.0.1',port:server.address().port,path,method,
      headers:{Host:'127.0.0.1:'+port,...headers}},res=>{
      let body=''
      res.on('data',chunk=>body+=chunk)
      res.on('end',()=>resolve([res.statusCode,body]))
    }).on('error',reject).end()
  })
  try{
    assert.deepEqual(await get('/devices'),[200,'[{"id":"test","label":"Example"}]'])
    assert.equal((await get('/'))[0],200)
    assert.equal((await get('/?lang=en'))[0],200)
    assert.equal((await get('/analysis.html?lang=zh-CN'))[0],200)
    assert.equal((await get('/?lang=en&command=x'))[0],404)
    assert.equal((await get('/stream/test?lang=en'))[0],404)
    assert.equal((await get('/',{Host:'different'}))[0],403)
    assert.equal((await get('/devices',{Origin:'https://different.example'}))[0],403)
    assert.equal((await get('/stream/test',{'Sec-Fetch-Site':'cross-site'}))[0],403)
    assert.equal((await get('/stream/unknown'))[0],404)
    assert.equal((await get('/stream/test',{},'POST'))[0],405)
    assert.equal((await get('/../config.example.json'))[0],404)
  } finally {server.shutdown()}
})

test('the documented native example names one camera unit and exposes both labels',()=>{
  const config=JSON.parse(readFileSync(new URL('./camera.example.json',import.meta.url),'utf8'))
  const d=profiles(config).get('camera')
  assert.equal(d.native,true)
  assert.equal(d.camera,undefined)
  assert.ok(d.label && d.labelEn)
  assert.equal(config.redirectS22,true)
  assert.match(d.run.at(-1),/--unit example\.service --camera$/)
  assert.deepEqual(d.allowed,['clients','tcp'])
  assert.match(d.timing.at(-1),/--camera-unit example\.service --seconds 60 --pipe$/)
})

test('the optional bookmark listener redirects only a local landing page',async()=>{
  const server=createBookmark()
  server.listen(0,'127.0.0.1')
  await once(server,'listening')
  const tryPath=(path,method='GET',host='127.0.0.1:'+bookmarkPort)=>new Promise((resolve,reject)=>{
    request({hostname:'127.0.0.1',port:server.address().port,path,method,headers:{Host:host}},res=>{
      res.resume()
      resolve([res.statusCode,res.headers.location])
    }).on('error',reject).end()
  })
  try {
    assert.deepEqual(await tryPath('/?lang=en'),[302,'http://127.0.0.1:'+port+'/?lang=en'])
    assert.deepEqual(await tryPath('/'),[302,'http://127.0.0.1:'+port+'/'])
    assert.equal((await tryPath('/probe/start','POST'))[0],405)
    assert.equal((await tryPath('//example.test/'))[0],404)
    assert.equal((await tryPath('/','GET','localhost'))[0],403)
  } finally {server.close()}
})

test('camera timing finds a fresh worker and stops when a viewer connects',()=>{
  const timing={binary:'/opt/edgescope-timing',worker:'camera'}
  const config={...device,camera:'native',timing,target:{unit:'cam.service'}}
  assert.throws(()=>make({...config,camera:undefined}))
  assert.throws(()=>make({...config,timing:{...timing,pid:9}}))
  assert.throws(()=>make({...config,target:{pid:9}}))
  const d=make(config).get('test')
  assert.match(d.timing.at(-1),/--camera-unit cam.service --seconds 60 --pipe$/)
  const children=[]
  const r=new Relay(d,()=>{const c=child();children.push(c);return c})
  function report(i,clients,event=0){
    const now=i*1e9
    const camera={schema_version:2,instance:'8',owner:5,recorder:6,now_ns:now,
      diagnostics:{clients},frame:{serial:i,phase:2,sent_ns:now,complete_ns:now,epoch:1,generation:3,
        event,busy:0,clients:0,completed:30*i,accepted:15*i,received:15*i,stale:0,reject:[0,0],
        health:1,preroll_ready:1,valid_ns:now,result_age:{source_ns:now-1e6,ready_ns:now,accept_ns:now,
        src_to_ready_ns:1e6,ready_to_accept_ns:0,src_to_accept_ns:1e6}}}
    children[0].stdout.write(JSON.stringify({...sample(i),camera})+'\n')
  }
  try{
    r.join(client())
    report(1,undefined)
    assert.equal(r.startTiming(),false)
    assert.equal(children.length,1)
    report(2,null)
    assert.equal(r.startTiming(),false)
    report(3,[],1)
    assert.equal(r.startTiming(),false)
    report(4,[])
    assert.ok(r.startTiming())
    report(5,[{fd:4,mode:'SETUP'}])
    assert.equal(r.timingState().active,false)
    assert.ok(children[1].stdin.writableEnded)
    assert.equal(r.startTiming(),false)
    report(6,[])
    assert.ok(r.startTiming())
    report(7,[])
    const interrupted=r.timingImpact
    r.stopTiming()
    assert.ok(interrupted.invalid)
    assert.ok(r.startTiming())
    assert.notEqual(r.timingImpact,interrupted)
    assert.deepEqual(r.timingImpact.base,[])
  } finally {r.stop()}
})

test('a short camera client lease owns any timing nested inside it',()=>{
  const timing={binary:'/opt/edgescope-timing',worker:'camera',seconds:12}
  const d=make({...device,camera:'native',timing,modules:['clients','io'],target:{unit:'cam.service'}}).get('test')
  const jobs=[]
  const r=new Relay(d,()=>{const c=child();jobs.push(c);return c})
  try{
    r.join(client())
    r.state='live'
    assert.ok(r.setDetail(['clients'],20))
    r.state='live'
    r.history.push({at:Date.now(),camera:{state:'live',key:'x',health:1,preroll:true,
      recording:false,clients:0,diagnostic:{clients:[]},age:54}})
    assert.ok(r.startTiming())
    assert.equal(r.timingState().seconds,12)
    const active=r.timingImpact={running:true}
    assert.ok(r.setDetail([],0))
    assert.equal(active.invalid,true)
    assert.equal(r.timingState().failed,false)
    assert.ok(jobs[2].stdin.writableEnded)
    assert.equal(r.timingState().active,false)
  }finally{r.stop()}
})

test('an offline base stops timing and recovers without restarting the probe',async()=>{
  const children=[]
  const p=make({...device,timing:{binary:'/opt/edgescope-timing',pid:89}}).get('test')
  const r=new Relay(p,()=>{const c=child();children.push(c);return c},{retry:5})
  try {
    r.join(client())
    children[0].stdout.write(JSON.stringify(sample())+'\n')
    const first=r.history[0].session
    assert.ok(r.startTiming())
    children[1].stdout.write('{"schema":"edgescope-timing/1","calls":5,"left":59,"run_ms":40}\n')
    children[0].emit('close')
    assert.equal(r.state,'offline')
    assert.equal(r.timingState().active,false)
    assert.ok(children[1].stdin.writableEnded)
    await wait(25)
    assert.equal(children.length,3)
    children[2].stdout.write(JSON.stringify(sample())+'\n')
    assert.equal(r.state,'live')
    assert.notEqual(r.history.at(-1).session,first)
    assert.equal(r.history.at(-1).timing,undefined)
    assert.equal(r.timingState().reading,null)
  } finally {r.stop()}
})

test('opt-in timing shares one bounded session and never retries an attachment',async()=>{
  const timing={binary:'/opt/edgescope-timing',pid:45}
  for(const bad of [{...timing,pid:'45'},{...timing,binary:'/opt/x;id'}])
    assert.throws(()=>make({...device,timing:bad}))
  const p=make({...device,timing}).get('test')
  assert.equal(p.timing.at(-1),'exec nice -n 10 /opt/edgescope-timing --pid 45 --seconds 60 --pipe')
  const jobs=[],x=client(),y=client()
  const r=new Relay(p,()=>{const c=child();jobs.push(c);return c},{timing:70,idle:500,retry:5})
  try{
    r.join(x);r.join(y)
    assert.equal(r.startTiming(),false)
    jobs[0].stdout.write(JSON.stringify(sample())+'\n')
    assert.ok(r.startTiming())
    assert.equal(r.startTiming(),false)
    jobs[1].stdout.write('{"schema":"edgescope-timing/1","calls":4,"left":59,"get_ms":1.3}\n')
    jobs[0].stdout.write(JSON.stringify(sample(2))+'\n')
    assert.equal(r.history.at(-1).timing.get_ms,1.3)
    r.stopTiming()
    assert.ok(jobs[1].stdin.writableEnded)
    assert.ok(r.startTiming())
    jobs[2].stdout.write('bad\n')
    await wait(20)
    assert.ok(r.timingState().failed)
    assert.equal(jobs.length,3)
    assert.ok(r.startTiming())
    await wait(95)
    assert.ok(jobs[3].stdin.writableEnded)
    assert.ok(r.startTiming())
    x.emit('close')
    assert.ok(r.timingState().active)
    y.emit('close')
    assert.ok(jobs[4].stdin.writableEnded)
    assert.equal(r.startTiming(),false)
  } finally {r.stop()}
})

test('agent and gateway publish identical module names',()=>{
  const list=readFileSync('agent/modules.hpp','utf8').match(/available_modules="([^"]+)"/)[1]
  assert.deepEqual(list.split(','),modules)
})

test('timed modules are validated, shared, shed and never retried after disconnect',async()=>{
  const base={...device,modules:['threads','io'],target:{pid:7}}
  for(const modules of [['bad'],['timing'],['clients'],['gpu','gpu'],[1],['io;true'],[]])
    assert.throws(()=>make({...base,modules}))
  assert.throws(()=>make({...base,pss:true}))
  assert.throws(()=>make({...base,timing:{pid:7,binary:'/test',seconds:61}}))
  const calls=[],jobs=[]
  const r=new Relay(make(base).get('test'),cmd=>{
    calls.push(cmd.at(-1))
    const job=child()
    jobs.push(job)
    return job
  },{retry:2})
  const a=client(),b=client()
  const send=(n,modules='')=>jobs.at(-1).stdout.write(JSON.stringify({...sample(n),modules})+'\n')
  try{
    r.join(a)
    r.join(b)
    send(1)
    for(const [names,s] of [[['io'],0],[['io'],61],[['io','io'],3],[['gpu'],5]])
      assert.equal(r.setDetail(names,s),false)
    assert.ok(r.setDetail(['threads','io'],5))
    assert.match(calls.at(-1),/--modules io,threads --duration 5$/)
    send(1,'io,threads')
    assert.equal(r.setDetail(['io'],2),false)
    send(2)
    assert.equal(r.selection,null)
    assert.ok(r.setDetail(['io'],10))
    jobs.at(-1).emit('close')
    await wait(25)
    assert.doesNotMatch(calls.at(-1),/modules/)
    send(1)
    assert.ok(r.setDetail(['io'],10))
    assert.ok(r.setDetail([],0))
    send(1)
    assert.ok(r.setDetail(['io'],10))
    a.emit('close')
    assert.ok(r.selection)
    b.emit('close')
    assert.equal(r.input.child,null)
  } finally { r.stop() }
})

test('a late first report is accepted and loss releases the timing pipe',async()=>{
  const p=make({...device,timing:{binary:'/opt/edgescope-timing',pid:7,seconds:15}}).get('test')
  const jobs=[]
  const r=new Relay(p,()=>{const c=child();jobs.push(c);return c})
  try{
    r.join(client())
    jobs[0].stdout.write(JSON.stringify(sample())+'\n')
    assert.ok(r.startTiming())
    await wait(2300)
    assert.ok(r.probe && !r.reading)
    const row={schema:'edgescope-timing/1',left:12,calls:15,setup_ms:1310,elapsed_ms:1001}
    jobs[1].stdout.write(JSON.stringify(row)+'\n')
    assert.equal(r.reading.setup_ms,1310)
    r.timingImpact={running:true}
    jobs[1].stdout.write(JSON.stringify({...row,loss:true})+'\n')
    assert.ok(!r.probe && r.timingFailed && jobs[1].stdin.writableEnded)
    assert.equal(r.timingImpact.invalid,true)
  }finally{r.stop()}
})

test('timing reports respect cleanup status, limit diagnostics and retain helper cost',()=>{
  const profile=make({...device,timing:{binary:'/opt/edgescope-timing',pid:7,seconds:14}}).get('test')
  const jobs=[]
  const r=new Relay(profile,()=>{const c=child();jobs.push(c);return c})
  try{
    r.join(client())
    jobs[0].stdout.write(JSON.stringify(sample())+'\n')
    const terminal=JSON.stringify({schema:'edgescope-timing/1',left:0,calls:14,helper_cpu_pct:1.4,guard_checks:21})+'\n'
    assert.ok(r.startTiming())
    jobs[1].stderr.write('private path /home/user\ncamera safety stop: changed-stale\n')
    jobs[1].emit('close',1)
    assert.equal(r.timingState().reason,'changed-stale')
    assert.ok(r.timingState().failed)
    assert.ok(r.startTiming())
    jobs[2].stdout.write(terminal)
    jobs[2].emit('close',1)
    assert.ok(r.timingState().failed)
    assert.equal(r.timingState().reason,null)
    assert.ok(r.startTiming())
    jobs[3].stdout.write(terminal)
    const active=r.timingImpact={running:true,invalid:false}
    jobs[3].emit('close',0)
    assert.equal(active.invalid,false)
    assert.equal(r.reading.helper_cpu_pct,1.4)
    assert.equal(r.reading.guard_checks,21)
    assert.equal(r.timingState().failed,false)
  } finally {r.stop()}
})

test('a zero countdown without process exit still trips the outer guard',async()=>{
  const p=make({...device,timing:{binary:'/opt/edgescope-timing',pid:7,seconds:11}}).get('test')
  const jobs=[]
  const r=new Relay(p,()=>{const c=child();jobs.push(c);return c},{timing:50})
  try{
    r.join(client())
    jobs[0].stdout.write(JSON.stringify(sample())+'\n')
    assert.ok(r.startTiming())
    jobs[1].stdout.write('{"schema":"edgescope-timing/1","left":0,"calls":6}\n')
    assert.ok(r.timingState().active)
    await wait(100)
    assert.ok(r.timingState().failed && !r.probe && jobs[1].stdin.writableEnded)
    assert.equal(jobs.length,2)
  } finally {r.stop()}
})

test('timing requests need an exact origin, opt-in header and configured profile',async()=>{
  const device2={...device,id:'probe',timing:{pid:7,binary:'/opt/edgescope-timing'}}
  const server=createMonitor(profiles({devices:[device,device2]}))
  server.listen(0,'127.0.0.1')
  await once(server,'listening')
  const post=(id,headers)=>new Promise((resolve,reject)=>{
    request({hostname:'127.0.0.1',port:server.address().port,method:'POST',path:'/timing/'+id+'/start',
      headers:{Host:'127.0.0.1:'+port,...headers}},res=>{res.resume();resolve(res.statusCode)}).on('error',reject).end()
  })
  try{
    const h={Origin:'http://127.0.0.1:'+port,'X-EdgeScope':'timing'}
    assert.equal(await post('test',h),404)
    assert.equal(await post('probe',{}),403)
    assert.equal(await post('probe',{...h,Origin:'http://localhost'}),403)
    assert.equal(await post('probe',{Origin:h.Origin}),403)
    assert.equal(await post('probe',h),409)
  } finally {server.shutdown()}
})
