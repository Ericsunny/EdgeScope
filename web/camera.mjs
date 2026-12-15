// Optional v4/v3/v2 adapter. It only receives snapshots, never sends trace controls.
const count=x=>Number.isSafeInteger(x) && x>=0
const value=x=>count(x)?x:null
const valid=x=>Number.isFinite(x) && x>=0
const round=x=>valid(x)?Number(x.toFixed(2)):null
const ms=x=>round(Number(x)/1e6)
const timeMs=n=>Number(n/1000000n)+Number(n%1000000n)/1e6
const max64=(1n<<64n)-1n
// Admission is independent of capture health and of an already open segment.
export function admission(s,f,volume) {
  const mask=v=>Number.isInteger(v)&&v>=0&&v<=3
  const count=v=>Number.isSafeInteger(v)&&v>=0
  const known=mask(s.admission)&&mask(f.admission)
  const flags=known?s.admission|f.admission:0
  const blocked=[flags&1,flags&2,volume>1,f.preroll_ready===0,f.cooldown===1,f.throttled===1]
  const complete=known && volume===1 && f.preroll_ready===1 && f.cooldown===0 && f.throttled===0
  const counts=f.open_reject
  return {wanted:mask(s.admission)?s.admission:null,applied:mask(f.admission)?f.admission:null,
    mismatch:known&&s.admission!==f.admission,
    allowed:blocked.some(Boolean)?false:complete?true:null,blocked:blocked.map(Boolean),
    seconds:count(s.blocked_ms)?s.blocked_ms/1000:null,
    counters:Array.isArray(counts)&&counts.length===6&&counts.every(count)?counts:null,
    orphans:count(s.orphans)?s.orphans:null,bytes:count(s.orphan_bytes)?s.orphan_bytes:null}
}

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

// Keep writer generations as decimal strings. A rate requires two samples of
// the same writer in one uninterrupted camera session.
function detail(data,previous,dt){
  if(!data || typeof data!=='object') return null
  const clients=Array.isArray(data.clients) && data.clients.length<=10 &&
    data.clients.every(x=>count(x?.fd) && ['PLAY','SETUP','changed'].includes(x.mode))
    ?data.clients.map(x=>({fd:x.fd,mode:x.mode,send:value(x.send_bytes),outside:x.outside===true,
      frames:value(x.frames),lag:round(x.lag_ms),skip:value(x.skip),evict:value(x.evict)})):null
  const w=data.writer
  if(!count(w?.phase) || w.phase>4 || typeof w.generation!=='string' ||
     !/^\d{1,20}$/.test(w.generation)) return {clients,writer:null}
  const diff=k=>w.phase && previous?.generation===w.generation && dt>0 && dt<=3 &&
    count(w[k]) && count(previous[k]) && previous[k]<=w[k]?round((w[k]-previous[k])/dt):null
  const writer={phase:w.phase,generation:w.generation,in_Bps:diff('in'),done_Bps:diff('done')}
  for(const k of ['tid','waiting','bytes','peak','in','done','errors','rejected','byte_limit','packet_limit'])
    writer[k]=value(w[k])
  for(const k of ['oldest_ms','consume_ms','io_ms','max_io_ms','max_wait_ms']) writer[k]=round(w[k])
  const o=w.observer
  if(o && count(o.count)){
    const stats=writer.observer={saved:o.saved===true}
    for(const k of ['count','reclaim_ms','max_ms','active_ms','pages','positive','decisions','requested_ms','first_reclaim_age_ms','first_positive_age_ms','unpaired','memcg'])
      stats[k]=round(o[k])
  }
  return {clients,writer}
}

// Latest completed managed scan, not a lifetime counter. A missing scanner
// must not clear an outstanding incident. v2/v3 can still prove partial risks.
export function storageAlert(s,volume,previous=null){
  const v4=s.schema_version===4
  const age=v4 && ns(s.audited_ns) && s.audited_ns>0n && s.audited_ns<=s.now_ns
    ?timeMs(s.now_ns-s.audited_ns):null
  const validAudit=age!==null && age<=130000 &&
    [s.invalid_receipts,s.invalid_media,s.failed_receipts,s.holds,s.orphans].every(count)
  const state=!v4?'unsupported':age>130000?'expired':validAudit?'fresh':'unavailable'
  const current=k=>validAudit?s[k]:null
  const orphan=s.schema_version===3?value(s.orphans):current('orphans')
  const conflicts=value(s.conflicts)
  const critical=volume===3 || current('invalid_receipts')>0 || current('invalid_media')>0 ||
    current('failed_receipts')>0 || current('holds')>0
  const warning=volume===2 || orphan>0 || conflicts>0
  const level=critical?'critical':warning?'warning':
    validAudit && volume===1 && conflicts===0?'clear':'unknown'
  const open=critical || warning || (level==='unknown' && previous?.open===true)
  const change=critical || warning ? (!previous?.open?'raised':
    previous.level!==level?'changed':null) : level==='clear' && previous?.open?'cleared':null
  return {state,level,open,change,ageSeconds:age===null?null:round(age/1000),
    receipts:current('invalid_receipts'),media:current('invalid_media'),
    failed:current('failed_receipts'),holds:current('holds'),orphans:orphan,conflicts}
}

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
      if (![2,3,4].includes(s.schema_version) || typeof s.instance!=='string' ||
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
        f.volume_sample_ms<=timeMs(s.now_ns) && timeMs(s.now_ns)-f.volume_sample_ms<=20000
      this.window=this.window.filter(x=>f.sent_ns-x.ns<=5500000000n).slice(-31)
      const base=this.window[0], dt=base?Number(f.sent_ns-base.ns)/1e9:0
      this.window.push({key,serial:f.serial,ns:f.sent_ns,completed:f.completed,accepted:f.accepted})
      this.observed=at
      const continuous=this.window.length>1 && prev?.key===key
      const diagnostic=detail(s.diagnostics,continuous?this.last.diagnostic?.writer:null,
        continuous?timeMs(s.now_ns)/1000-this.last.nowMs/1000:0)
      const probe=s.host?.probe
      const timing=probe?.attached && probe.left>0 ? Object.fromEntries(
        ['run_ms','get_ms','post_ms','wait_ms','run_wait_ms','get_wait_ms','wait_calls','detect_max_ms','post_cpu_ms','rga','jobs','calls','detect_ms','infer_ms','other_ms']
          .map(k=>[k,round(probe[k])])) : null
      const storage=storageAlert(s,volume?f.volume_state:null,
        this.last.key===key?this.last.storage:null)
      return this.last={
        state:'live', key, serial:f.serial, nowMs:timeMs(s.now_ns), sentMs:timeMs(f.sent_ns),
        gate:admission(s,f,volume?f.volume_state:0),storage,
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
        errors:value(s.errors),retries:value(s.retries),timing,diagnostic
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
