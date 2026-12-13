import { spawn } from 'node:child_process'
import { fileURLToPath } from 'node:url'
import { randomUUID } from 'node:crypto'
import { StringDecoder } from 'node:string_decoder'

const simple = /^[A-Za-z0-9][A-Za-z0-9._-]{0,62}$/
const safePath = /^\/[A-Za-z0-9_./-]+$/
const localAgent = fileURLToPath(new URL('../build/edgescope', import.meta.url))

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
    const run = local ? [binary,...args] : ['ssh','-T','-o','BatchMode=yes',
      '-o','StrictHostKeyChecking=yes','-o','ClearAllForwardings=yes','-o','ConnectTimeout=6',
      '-o','ServerAliveInterval=5','-o','ServerAliveCountMax=2',d.ssh,
      ['exec','nice','-n','10',binary,...args].join(' ')]
    devices.set(d.id, {id:d.id, label:d.label, run})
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
export class Relay {
  constructor(profile, open=launch, times={}) {
    this.profile = profile
    this.open = open
    this.times = {idle:2000, retry:1500, first:10000, stale:5000, ...times}
    this.clients = new Set()
    this.history = []
    this.state = 'connecting'
    this.fails = 0
  }
  join(res) {
    clearTimeout(this.idle)
    this.clients.add(res)
    this.prune(Date.now())
    const snap = {history:this.history, state:this.state, latest:this.latest}
    res.write('retry: 2000\n\n'+encode('snapshot',snap))
    res.once('close',()=>{
      this.clients.delete(res)
      if (!this.clients.size) {
        clearTimeout(this.retry)
        this.retry = null
        this.idle = setTimeout(()=>this.stop(),this.times.idle)
      }
    })
    if (!this.child && !this.retry) this.start()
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
  detach() {
    clearTimeout(this.watch)
    const child = this.child
    this.child = null
    this.latest = null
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
    clearTimeout(this.idle)
    this.retry = null
    this.detach()
    this.state = 'connecting'
    this.fails = 0
  }
  start() {
    this.retry = null
    if (!this.clients.size || this.child) return
    const child = this.child = this.open(this.profile.run)
    const session = randomUUID().slice(0,12)
    let pending = '', lastSeq = 0, lastTime = -1
    const decoder = new StringDecoder('utf8')
    const fail = () => {
      if (this.child !== child) return
      this.detach()
      this.state = 'offline'
      this.send('status',this.state)
      if (this.clients.size) {
        const delay = Math.min(15000,this.times.retry*2**Math.min(5,this.fails++))
        this.retry = setTimeout(()=>this.start(),delay)
      }
    }
    child.once('error',fail)
    child.once('close',fail)
    child.stdin.on('error',fail)
    child.stdout.on('error',fail)
    child.stderr.resume()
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
          const packet = JSON.parse(line)
          const p = point(packet,Date.now(),session)
          if (p.seq<=lastSeq || p.mono<=lastTime) return fail()
          lastSeq=p.seq
          lastTime=p.mono
          if (this.history.at(-1)?.at>p.at) this.history=[]
          this.history.push(p)
          this.prune(p.at)
          this.latest = packet
          this.state = 'live'
          this.fails = 0
          clearTimeout(this.watch)
          this.watch = setTimeout(fail,this.times.stale)
          this.send('sample',{point:p,packet})
        } catch { return fail() }
      }
    })
  }
}
