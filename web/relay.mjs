import {Impact} from './impact.mjs'
import {Camera} from './camera.mjs'
import {Growth} from './growth.mjs'
import { spawn } from 'node:child_process'
import { existsSync } from 'node:fs'
import { fileURLToPath } from 'node:url'
import { randomUUID } from 'node:crypto'
import { StringDecoder } from 'node:string_decoder'

export const modules=Object.freeze('threads,switches,io,fd,pss,devices,clients,tcp,gpu,bsp'.split(','))
const simple = /^[A-Za-z0-9][A-Za-z0-9._-]{0,62}$/
const safePath = /^\/[A-Za-z0-9_./-]+$/
// Local collector resolution, in order: EDGESCOPE_AGENT_PATH, the in-tree
// build output (source checkout), then an installed binary next to the
// workstation package (../bin/edgescope from a release tarball).
// A profile's explicit `binary` still wins over all of these.
export function localAgentPath(env=process.env, exists=existsSync) {
  if (env.EDGESCOPE_AGENT_PATH) return env.EDGESCOPE_AGENT_PATH
  const inTree = fileURLToPath(new URL('../build/edgescope', import.meta.url))
  if (exists(inTree)) return inTree
  const packaged = fileURLToPath(new URL('../bin/edgescope', import.meta.url))
  if (exists(packaged)) return packaged
  return inTree
}
const localAgent = localAgentPath()

// A profile belongs to the local operator. The browser only supplies its ID.
// SSH runs a remote shell even when local spawn() has shell:false. Keep each
// remote argument in a strict alphabet and never interpolate user URL data.
export function profiles(config) {
  const devices = new Map()
  if (!Array.isArray(config?.devices) || !config.devices.length || config.devices.length > 16)
    throw Error('Expected 1 to 16 device profiles')
  for (const d of config.devices) {
    if (!d || typeof d.id !== 'string' || !simple.test(d.id) || devices.has(d.id) ||
        typeof d.label !== 'string' || !d.label.trim() || d.label.length > 64)
      throw Error('Invalid or duplicate device profile')
    const local = d.local === true
    if (local ? d.ssh !== undefined : typeof d.ssh !== 'string' || !simple.test(d.ssh))
      throw Error('Choose one SSH alias or local:true')
    const binary = local && !d.binary ? localAgent : d.binary
    if (typeof binary !== 'string' || !safePath.test(binary) || binary.includes('..'))
      throw Error('Expected absolute Linux path to collector')
    const args = ['--pipe']
    if (d.compact!==undefined && typeof d.compact!=='boolean') throw Error('Invalid compact')
    if (d.compact) args.push('--compact')
    if (d.gpuBusy!==undefined && typeof d.gpuBusy!=='boolean') throw Error('Invalid gpuBusy')
    if (d.gpuBusy) args.push('--gpu-busy')
    if (d.target !== undefined) {
      const keys = Object.keys(d.target ?? {})
      if (keys.length !== 1) throw Error('Choose one target')
      const key = keys[0], val = d.target[key]
      const numeric = ['pid','tid'].includes(key) && Number.isInteger(val) && val>0 && val<=2147483647
      const named = key==='name' && typeof val==='string' && simple.test(val)
      const unit = key==='unit' && typeof val==='string' && /^[a-zA-Z0-9_.@:-]{1,247}\.service$/.test(val)
      if (!numeric && !named && !unit) throw Error('Invalid target')
      args.push('--'+key, String(val))
    }
    if (d.fdDetail!==undefined && typeof d.fdDetail!=='boolean') throw Error('Invalid fdDetail')
    if (d.fdDetail && !d.target) throw Error('fdDetail requires a target')
    if (d.fdDetail) args.push('--fd-detail')
    if (d.taskDetail!==undefined && typeof d.taskDetail!=='boolean') throw Error('Invalid taskDetail')
    if (d.taskDetail && !d.target) throw Error('taskDetail requires a target')
    if (d.taskDetail) args.push('--task-detail')
    if (d.pss!==undefined && typeof d.pss!=='boolean') throw Error('Invalid pss')
    if (d.pss && !d.target) throw Error('pss requires a target')
    if (d.pss) args.push('--pss')
    const native=d.camera==='native'
    if (d.cameraDetail!==undefined && (typeof d.cameraDetail!=='boolean' || !native))
      throw Error('cameraDetail requires a native camera')
    if (native) {
      if (!d.target?.pid && !d.target?.unit) throw Error('Native camera needs supervisor PID or unit')
      args.push('--camera')
      if (d.cameraDetail) args.push('--camera-detail')
    }
    if(d.share!==undefined && typeof d.share!=='boolean') throw Error('Invalid share')
    if(d.share && (d.fdDetail || d.taskDetail || d.pss || d.cameraDetail || d.gpuBusy))
      throw Error('Sharing requires basic collection')
    if(d.share) args.push('--share')
    const run = local ? [binary,...args] : ['ssh','-T','-o','BatchMode=yes',
      '-o','StrictHostKeyChecking=yes','-o','ClearAllForwardings=yes','-o','ConnectTimeout=6',
      '-o','ServerAliveInterval=5','-o','ServerAliveCountMax=2',d.ssh,
      ['exec','nice','-n','10',binary,...args].join(' ')]
    let camera
    if (!native && d.camera!==undefined) {
      const path=d.camera?.binary
      const pid=d.camera?.supervisor
      if (typeof path!=='string' || !safePath.test(path) || path.includes('..') ||
          (pid!==undefined && (!Number.isInteger(pid) || pid<1 || pid>2147483647)))
        throw Error('Invalid camera monitor path or supervisor')
      const flags=pid===undefined?['--dashboard']:['--supervisor',String(pid)]
      camera=local?[path,...flags]:[...run.slice(0,-1),['exec','nice','-n','10',path,...flags].join(' ')]
    }
    if (d.labelEn!==undefined && (typeof d.labelEn!=='string' || !d.labelEn.trim() || d.labelEn.length>64))
      throw Error('Invalid English label')
    const allowed=d.modules
    if(allowed!==undefined && (!Array.isArray(allowed) || !allowed.length ||
      new Set(allowed).size!==allowed.length || !allowed.every(n=>modules.includes(n) &&
        (['devices','gpu','bsp'].includes(n) || (n==='clients'?native:!!d.target))) ||
      d.fdDetail || d.taskDetail || d.pss || d.cameraDetail || d.gpuBusy))
      throw Error('Invalid module allowlist or persistent detail conflict')
    let timing, cameraWorker=false
    if(d.timing!==undefined){
      const {binary:path,pid,worker,seconds=60}=d.timing??{}
      if(!Number.isInteger(seconds) || seconds<1 || seconds>60) throw Error('Invalid timing seconds')
      cameraWorker=worker==='camera'
      if(worker!==undefined && (!cameraWorker || !native || !d.target?.unit || pid!==undefined))
        throw Error('Camera timing requires the native camera unit without a fixed PID')
      if(typeof path!=='string' || !safePath.test(path) || path.includes('..') ||
          (!cameraWorker && (!Number.isInteger(pid) || pid<1 || pid>2147483647)))
        throw Error('Invalid timing binary or worker PID')
      const target=cameraWorker?['--camera-unit',d.target.unit]:['--pid',String(pid)]
      const cmd=[path,...target,'--seconds',String(seconds),'--pipe']
      timing=local?cmd:[...run.slice(0,-1),['exec','nice','-n','10',...cmd].join(' ')]
    }
    devices.set(d.id, {id:d.id,label:d.label,labelEn:d.labelEn,run,camera,native,timing,cameraWorker,local,allowed,share:d.share===true,seconds:d.timing?.seconds??60,compact:d.compact===true})
  }
  return devices
}

function launch([command,...args]) {
  return spawn(command, args, {shell:false, windowsHide:true, stdio:['pipe','pipe','pipe']})
}

export function point(s, at, session) {
  const l = s?.linux
  if (s?.schema !== 'edgescope/1' || !Number.isSafeInteger(s.seq) || s.seq<1 ||
      !Number.isSafeInteger(s.mono_ms) || !s.host || !l?.memory ||
      ![l.cores,l.thermal,l.network,l.disks,l.target?.items].every(Array.isArray) ||
      (s.rockchip!==null && ![s.rockchip?.npu,s.rockchip?.isp,s.rockchip?.clocks].every(Array.isArray)))
    throw Error('Unsupported telemetry')
  const {MemTotal_kib:total, MemAvailable_kib:available} = l.memory
  const temperatures = l.thermal.map(t=>t.celsius).filter(Number.isFinite)
  const npus = s.rockchip?.npu.map(c=>c.pct).filter(Number.isFinite) ?? []
  const sum = (items,key) => items.length && items.every(t=>Number.isFinite(t[key]))
    ? items.reduce((v,t)=>v+t[key],0) / 1024 : null
  const network = l.network.filter(x=>x.name!=='lo')
  return {
    at,session,seq:s.seq,mono:s.mono_ms,
    cpu:l.cpu_pct, rx:sum(network,'rx_Bps'), tx:sum(network,'tx_Bps'),
    // A logical device may account for the same transfer as a physical disk.
    reads:l.disks.length===1 ? sum(l.disks,'read_Bps') : null,
    writes:l.disks.length===1 ? sum(l.disks,'write_Bps') : null,
    ram:total>0 && Number.isFinite(available) ? 100*(total-available)/total : null,
    temp:temperatures.length ? Math.max(...temperatures) : null,
    npu:npus.length ? Math.max(...npus) : null
  }
}

const encode = (event, data) => 'event: '+event+'\ndata: '+JSON.stringify(data)+'\n\n'
class Feed {
  constructor(command,open,times,consume,offline) {
    this.command=command
    this.open=open
    this.times=times
    this.consume=consume
    this.offline=offline
    this.fails=0
    this.child=null
  }
  detach() {
    clearTimeout(this.watch)
    const child = this.child
    this.child = null
    if (!child) return
    child.stdin.end()
    if (child.exitCode===null && child.signalCode==null) {
      const deadline = setTimeout(()=>{ if (child.exitCode===null) child.kill() },2000)
      deadline.unref()
      child.once('close',()=>clearTimeout(deadline))
    }
  }
  stop() {
    clearTimeout(this.retry)
    this.retry = null
    this.detach()
    this.enabled = false
    this.fails = 0
  }
  start() {
    this.retry = null
    this.enabled=true
    if (this.child) return
    const child = this.child = this.open(this.command)
    const session = randomUUID().slice(0,12)
    let pending = ''
    const decoder = new StringDecoder('utf8')
    let diagnostic=''
    const fail = (code=null) => {
      if (this.child !== child) return
      this.detach()
      this.offline(code,diagnostic)
      if (this.enabled) {
        const delay = Math.min(15000,this.times.retry*2**Math.min(5,this.fails++))
        this.retry = setTimeout(()=>this.start(),delay)
      }
    }
    child.once('error',fail)
    child.once('close',fail)
    child.stdin.on('error',fail)
    child.stdout.on('error',fail)
    if(this.captureStop) child.stderr.on('data',data=>{
      diagnostic=(diagnostic+data.toString('utf8')).slice(-512)
    })
    else child.stderr.resume()
    this.watch = setTimeout(fail,this.times.first)
    child.stdout.on('data',bytes=>{
      if (this.child!==child) return
      pending += decoder.write(bytes)
      const rows = pending.split('\n')
      pending = rows.pop()
      if (pending.length>524288) return fail()
      for (const line of rows) {
        if (!line.trim()) continue
        try {
          if (line.length>524288) return fail()
          this.consume(line,session)
          if(this.child!==child) return
          this.fails = 0
          clearTimeout(this.watch)
          this.watch = setTimeout(fail,this.times.stale)
        } catch { return fail() }
      }
    })
  }
}

export function timingSafe(c){
  return c?.state==='live' && c.health===1 && c.preroll===true && c.recording===false &&
    c.clients===0 && c.diagnostic?.clients?.length===0 && Number.isFinite(c.age)
}

export class Relay {
  constructor(profile, open=launch, times={}) {
    this.profile = profile
    this.impact=new Impact()
    this.growth=new Growth()
    this.open = open
    this.times = {idle:2000, retry:1500, first:10000, stale:5000, ...times}
    this.clients = new Set()
    this.history = []
    this.state = 'connecting'
    this.input=new Feed(profile.run,open,this.times,(line,session)=>this.sample(line,session),()=>{
      if(this.selection) {
        this.clearDetail()
        this.send('detail',this.detailState())
      }
      // A reconnect can resolve to a different task lifetime. Clear even the
      // last stopped result and broadcast the reset to existing tabs.
      this.reading=null
      this.timingFailed=false
      this.stopReason=null
      this.timingImpact=null
      if(this.probe) this.stopTiming()
      else if(this.profile.timing) this.send('timing',this.timingState())
      this.state='offline'
      this.latest=null
      this.camera?.reset()
      this.send('status',this.state)
    })
    if (profile.native) this.camera=new Camera()
    if (profile.camera) {
      this.camera=new Camera()
      this.monitor=new Feed(profile.camera,open,this.times,
        line=>this.camera.read(line),()=>this.camera.reset('offline'))
    }
  }
  get child(){return this.input.child}
  detailState(){
    return {allowed:this.profile.allowed,active:this.selection??[],left:this.latest?.detail_left??0,
      shed:this.latest?.shed===true}
  }
  clearDetail(){
    clearTimeout(this.lease)
    this.selection=null
    this.input.command=this.profile.run
  }
  setDetail(names,seconds){
    const p=this.profile
    if(!p.allowed || !this.clients.size) return false
    if(this.probe){
      if(names.length || !this.selection) return false
      this.stopTiming()
    }
    if(names.length){
      if(this.selection || this.state!=='live' || new Set(names).size!==names.length ||
          !names.every(n=>p.allowed.includes(n)) || !Number.isInteger(seconds) || seconds<1 || seconds>60)
        return false
    } else if(!this.selection) return false
    this.input.stop()
    this.clearDetail()
    if(names.length){
      this.selection=[...names].sort()
      const flags=['--modules',this.selection.join(','),'--duration',String(seconds)]
      // Give a bounded lease its own stream. Other basic viewers stay attached.
      const run=p.share?(p.local?p.run.slice(0,-1):
        [...p.run.slice(0,-1),p.run.at(-1).replace(/ --share$/,'')]):p.run
      this.input.command=p.local?[...run,...flags]:
        [...run.slice(0,-1),[run.at(-1),...flags].join(' ')]
      // Never renew a lease on reconnect, even on an old or stalled agent.
      this.lease=setTimeout(()=>this.setDetail([],0),seconds*1000+this.times.first)
    }
    this.latest=null
    this.state='connecting'
    this.camera?.reset()
    this.send('status',this.state)
    this.send('detail',this.detailState())
    this.input.start()
    return true
  }
  timingState(){
    return {reason:this.stopReason??null,seconds:this.profile.seconds,active:!!this.probe,reading:this.reading??null,failed:!!this.timingFailed,
      restricted:!!this.profile.cameraWorker}
  }
  startTiming(){
    if(!this.profile.timing || this.probe || !this.clients.size || this.state!=='live') return false
    // A native camera can use a short client-list lease instead of a
    // permanent descriptor walk. The shorter of the two lifetimes wins.
    if(this.selection && !(this.profile.cameraWorker && this.selection.join(',')==='clients')) return false
    if(this.profile.cameraWorker){
      const point=this.history.at(-1)
      if(!timingSafe(point?.camera) || Date.now()-point.at>2000) return false
      this.probeKey=point.camera.key
      // A restart between two base samples cannot share the previous run.
      if(this.timingImpact?.running) this.timingImpact=new Impact()
    }
    this.reading=null
    this.timingFailed=false
    this.stopReason=null
    const probe=this.probe=new Feed(this.profile.timing,this.open,this.times,line=>{
      const row=JSON.parse(line)
      if(row.schema!=='edgescope-timing/1' || !Number.isInteger(row.left) || row.left<0 ||
          row.left>60 || !Number.isSafeInteger(row.calls) || row.calls<0) throw Error('Invalid timing')
      const values={}
      for(const key of ['setup_ms','elapsed_ms','setup_cpu_ms','helper_cpu_pct','guard_checks','child_checks','run_ms','get_ms','post_ms','post_cpu_ms','wait_ms','run_wait_ms','get_wait_ms','wait_calls','detect_max_ms','detect_ms','infer_ms','other_ms','rga','jobs'])
        values[key]=Number.isFinite(row[key]) && row[key]>=0?row[key]:null
      this.reading={at:Date.now(),...values,calls:row.calls,left:row.left,loss:row.loss===true}
      this.send('timing',this.timingState())
      if(row.loss) this.stopTiming(true)
    },(code,diagnostic)=>{
      // A final reading does not establish successful tracefs cleanup.
      const failed=code!==0 || !this.reading || this.reading.left>0
      if(failed){
        const reason=diagnostic?.match(/^camera (?:safety stop|preflight|changed during setup): ([a-z0-9_-]{1,55})\r?$/m)
        this.stopReason=reason?.[1]??null
      }
      this.stopTiming(failed)
    })
    probe.captureStop=true
    this.deadline=setTimeout(()=>this.stopTiming(true),this.times.timing??((this.profile.seconds??60)*1000+3000))
    try { probe.start() } catch { this.stopTiming(true); return false }
    this.send('timing',this.timingState())
    return true
  }
  stopTiming(failed=null){
    if(!this.probe) return
    clearTimeout(this.deadline)
    this.probe.stop()
    this.probe=null
    // Only the close handler can confirm a successful end. A manual
    // cancellation is quiet but cannot produce a completed comparison.
    this.timingFailed=failed===true
    if(failed!==false && this.timingImpact?.running) this.timingImpact.invalid=true
    this.send('timing',this.timingState())
  }
  join(res) {
    clearTimeout(this.idle)
    this.clients.add(res)
    this.prune(Date.now())
    const snap = {history:this.history, state:this.state, latest:this.latest}
    if(this.profile.allowed) snap.detail=this.detailState()
    if(this.profile.timing) snap.timing=this.timingState()
    res.write('retry: 2000\n\n'+encode('snapshot',snap))
    res.once('close',()=>{
      this.clients.delete(res)
      if (!this.clients.size) {
        this.stopTiming()
        if(this.selection) return this.stop()
        this.idle = setTimeout(()=>this.stop(),this.times.idle)
      }
    })
    if (!this.input.enabled) this.input.start()
    if (this.monitor && !this.monitor.enabled) this.monitor.start()
  }
  send(event, data) {
    const frame = encode(event,data)
    for (const res of this.clients) {
      if (res.writableLength > 512*1024) res.destroy()
      else res.write(frame)
    }
  }
  prune(at) {
    while (this.history.length && (this.history.length>901 || at-this.history[0].at>900000))
      this.history.shift()
  }
  stop() {
    clearTimeout(this.idle)
    this.stopTiming()
    this.reading=null
    this.timingFailed=false
    this.stopReason=null
    this.timingImpact=null
    this.clearDetail()
    this.input.stop()
    this.monitor?.stop()
    this.camera?.reset()
    this.latest=null
    this.state='connecting'
  }
  sample(line,session) {
    const packet=JSON.parse(line)
    const last=this.history.at(-1)
    if (packet?.host_ref!==undefined) {
      if (!this.profile.compact || packet.host_ref!==1 || packet.host!==undefined ||
          packet.seq<=1 || last?.session!==session || !this.latest?.host)
        throw Error('Invalid host reference')
      packet.host=this.latest.host
      delete packet.host_ref
    }
    const p=point(packet,Date.now(),session)
    // No endpoints, raw socket identity or free-form strings in history/exports.
    const tcp=packet.tcp
    delete packet.tcp
    if(this.selection?.includes('tcp') && packet.modules===this.selection.join(',') &&
       tcp?.schema==='edgescope-tcp/1' && tcp.mono_ms===p.mono &&
       Array.isArray(tcp.items) && tcp.items.length<=32){
      const keys=['client_index','send_bytes','rtt_ms','cwnd_segments','notsent_bytes',
        'retrans_total','interval_ms','retrans_delta','retrans_s','rwnd_limited_us','rwnd_delta_us']
      const states=['ok','short','changed','unavailable','unsupported','no_match','denied','timeout','invalid']
      const status=['ok','limited','no_target','namespace_or_changed',...states].includes(tcp.status)?tcp.status:'invalid'
      const items=[]
      for(const t of tcp.items) {
        if(!Number.isSafeInteger(t?.id) || t.id<1 || !['IPv4','IPv6'].includes(t.family) ||
           !states.includes(t.state) || !['proc','proc+inet_diag'].includes(t.source)) continue
        const row={id:t.id,family:t.family,state:t.state,source:t.source}
        for(const key of keys) row[key]=Number.isFinite(t[key]) && t[key]>=0?t[key]:null
        items.push(row)
      }
      p.tcp={schema:tcp.schema,mono_ms:p.mono,status:items.length===tcp.items.length?status:'invalid',items}
    }
    if (last?.session===session && (p.seq<=last.seq || p.mono<=last.mono))
      throw Error('Non-monotonic input')
    const target=packet.linux.target
    const hints=this.growth.update(session,target,p.mono)
    delete target.growth
    if(hints.length) target.growth=hints
    if (this.camera) {
      if(this.profile.native){
        const detail=this.impact.step(packet,packet.modules)
        if(detail) p.impact=detail
        if(this.profile.cameraWorker){
          // A client-list lease can span the full timing experiment. Use
          // its own preceding samples as the reference, with identical work.
          const mode=packet.modules??''
          if(!this.timingImpact || this.timingMode!==mode){
            this.timingImpact=new Impact()
            this.timingMode=mode
          }
          const timing=this.timingImpact.step(packet,this.probe?'timing':'')
          if(timing) p.impact=timing
        }
        this.camera.read(JSON.stringify(packet.camera??{unavailable:true}),p.at)
        delete packet.camera
      }
      const c=p.camera=this.camera.current(p.at,p.mono)
      if(this.profile.cameraWorker){
        c.timingSafe=timingSafe(c)
        if(this.probe && (!c.timingSafe || c.key!==this.probeKey ||
          ['gaps','stale','errors','encoder','returns','failed'].some(k=>c[k]>last?.camera?.[k])))
          this.stopTiming(true)
      }
      p.fps=c.fps??null
      p.hz=c.hz??null
      p.age=c.age??null
      p.queue=Number.isFinite(c.queue)?c.queue/1024:null
    }
    if(this.probe && this.reading && !this.reading.loss && p.at-this.reading.at<1500)
      p.timing=this.reading
    if (last?.at>p.at) this.history=[]
    this.history.push(p)
    this.prune(p.at)
    this.latest=packet
    if(this.selection){
      if(packet.modules!==this.selection.join(',')) {
        this.stopTiming()
        if(this.profile.share){
          const lease=this.selection
          queueMicrotask(()=>{if(this.selection===lease) this.setDetail([],0)})
        } else this.clearDetail()
      }
      this.send('detail',this.detailState())
    }
    this.state='live'
    this.send('sample',{point:p,packet})
  }
}
