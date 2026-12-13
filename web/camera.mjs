// Optional v2 adapter. It only receives snapshots, never sends trace controls.
const count=x=>Number.isSafeInteger(x) && x>=0
const value=x=>count(x)?x:null
const valid=x=>Number.isFinite(x) && x>=0
const round=x=>valid(x)?Number(x.toFixed(2)):null
const ms=x=>round(Number(x)/1e6)
const timeMs=n=>Number(n/1000000n)+Number(n%1000000n)/1e6
const max64=(1n<<64n)-1n
export function decodeSnapshot(line){
  // Quote decimal tokens before the JSON parser can round them to binary64.
  const exact=line.replace(/("(?:instance|[a-z_]+_ns)"\s*:\s*)(\d+)(?=\s*[,}])/g,'$1"$2"')
  return JSON.parse(exact,(key,v)=>{
    if (key!=='instance' && !key.endsWith('_ns')) return v
    if (typeof v!=='string' || !/^(0|[1-9]\d{0,19})$/.test(v) || BigInt(v)>max64)
      throw Error('Invalid uint64')
    return key==='instance'?v:BigInt(v)
  })
}
const ns=x=>typeof x==='bigint'
const flag=x=>[0,1].includes(x)?Boolean(x):null
const blank=state=>({state})

export class Camera {
  constructor(){this.reset()}
  reset(state='waiting'){
    this.window=[]
    this.observed=0
    this.last=blank(state)
    return this.last
  }
  read(line,at=Date.now()){
    try {
      const s=typeof line==='string'?decodeSnapshot(line):line
      if (s.unavailable) return this.reset()
      const f=s.frame
      if (s.schema_version!==2 || typeof s.instance!=='string' ||
          !/^[1-9]\d{0,19}$/.test(s.instance) || !f || !Array.isArray(f.reject) ||
          ![s.now_ns,f.sent_ns,f.complete_ns].every(ns) ||
          ![s.owner,s.recorder,f.serial,f.epoch,f.generation,
            f.completed,f.received,f.accepted,f.stale,...f.reject].every(count) ||
          !s.owner || !s.recorder || f.sent_ns>s.now_ns || f.received<f.accepted ||
          f.reject[1]!==f.stale) return this.reset('invalid')
      if (s.closing || f.phase!==2 || !f.serial || !f.complete_ns ||
          f.complete_ns>f.sent_ns || s.now_ns-f.complete_ns>2000000000n) return this.reset('stalled')
      const key=[s.instance,s.recorder,f.epoch,f.generation].join('/')
      const prev=this.window.at(-1)
      if (prev && (key!==prev.key || f.serial<=prev.serial || f.sent_ns<=prev.ns ||
          f.sent_ns-prev.ns>3000000000n || f.completed<prev.completed || f.accepted<prev.accepted))
        this.window=[]
      const a=f.result_age
      if (a && (![a.source_ns,a.ready_ns,a.accept_ns,a.src_to_ready_ns,a.src_to_accept_ns,
          a.ready_to_accept_ns].every(ns) || a.accept_ns!==f.valid_ns ||
          a.ready_ns-a.source_ns!==a.src_to_ready_ns || a.accept_ns-a.ready_ns!==a.ready_to_accept_ns ||
          a.accept_ns-a.source_ns!==a.src_to_accept_ns || a.src_to_accept_ns>200000000n))
        return this.reset('invalid')
      const fresh=a && f.health===1 && f.valid_ns<=f.sent_ns && s.now_ns-f.valid_ns<=2000000000n
      const volume=count(f.volume_sample_ms) && f.volume_sample_ms>0 &&
        Math.abs(timeMs(s.now_ns)-f.volume_sample_ms)<=20000
      this.window=this.window.filter(x=>f.sent_ns-x.ns<=5500000000n).slice(-31)
      const base=this.window[0], dt=base?Number(f.sent_ns-base.ns)/1e9:0
      this.window.push({key,serial:f.serial,ns:f.sent_ns,completed:f.completed,accepted:f.accepted})
      this.observed=at
      const probe=s.host?.probe
      const timing=probe?.attached && probe.left>0 ? Object.fromEntries(
        ['run_ms','get_ms','post_ms','wait_ms','post_cpu_ms','rga','jobs','calls','detect_ms','infer_ms','other_ms']
          .map(k=>[k,round(probe[k])])) : null
      return this.last={
        state:'live', key, serial:f.serial, nowMs:timeMs(s.now_ns), sentMs:timeMs(f.sent_ns),
        owner:s.owner,pid:s.recorder,completed:f.completed,accepted:f.accepted,received:f.received,
        fps:dt>=.4?round((f.completed-base.completed)/dt):null,
        hz:dt>=.4?round((f.accepted-base.accepted)/dt):null,seconds:round(dt),
        age:fresh?ms(a.src_to_accept_ns):null, ready:fresh?ms(a.src_to_ready_ns):null,
        lag:fresh?ms(a.ready_to_accept_ns):null, result:fresh?{
          source:String(a.source_ns),ready:String(a.ready_ns),accept:String(a.accept_ns)}:null,
        preroll:flag(f.preroll_ready),busy:flag(f.busy),queue:value(f.queue_bytes),peak:value(f.queue_peak),
        free:volume?value(f.free_mb):null,volume:volume?value(f.volume_state):null,
        clients:value(f.clients),skipped:value(f.skipped),lagPackets:value(f.lag_packets),
        rejected:f.reject,stale:f.stale,positive:value(f.positive),gaps:value(f.gaps),
        epoch:f.epoch,generation:f.generation,mismatch:f.reject.reduce((n,v,i)=>n+(i===1?0:v),0),
        recording:f.busy===1 || f.event>0?true:f.busy===0 && f.event===0?false:null,
        health:value(f.health),event:value(f.event),sealed:value(f.sealed),failed:value(f.failed),
        recovery:value(f.recovery_count),encoder:value(f.encoder_failures),returns:value(f.return_failures),
        refused:value(f.refused),pending:value(s.pending),delivery:value(s.delivered),
        errors:value(s.errors),retries:value(s.retries),timing
      }
    } catch {return this.reset('invalid')}
  }
  current(at,mono){
    const c=this.last
    if (c.state!=='live') return c
    if (at<this.observed || at-this.observed>2000 || Math.abs(c.nowMs-mono)>2000 ||
        mono-c.sentMs>2000) return this.reset('stalled')
    return {...c,...(c.result && mono-timeMs(BigInt(c.result.accept))>2000 ?
      {result:null,age:null,ready:null,lag:null}: {})}
  }
}
