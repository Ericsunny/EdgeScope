// Shared by the offline browser page and Node CLI. No filesystem or network here.
export const fields={
  storage_level:'存储级别',audit_age_s:'巡检年龄 · s',invalid_receipts:'坏回执',invalid_media:'媒体异常',
  failed_receipts:'失败回执',delivery_holds:'挂起任务',orphan_groups:'未归属段',delivery_conflicts:'交付冲突',
  even_opens:'偶相位开段数',odd_opens:'奇相位开段数',
  wait_ms:'锁申请至获得 · ms',hold_ms:'持锁 · ms',
  interval_ms:'编码完成间隔 · ms',dq_interval_ms:'出队间隔 · ms',process_ms:'出队至编码完成 · ms',buffer_ms:'持有缓冲 · ms',
  cpu_pct:'CPU · %',memory_pct:'内存 · %',npu_peak_pct:'NPU · %',temp_max_c:'最高温度 · °C',
  rx_KiB_s:'接收 · KiB/s',tx_KiB_s:'发送 · KiB/s',read_KiB_s:'读 · KiB/s',write_KiB_s:'写 · KiB/s',
  main_fps:'主路处理 · fps',accepted_hz:'检测接受 · Hz',age_ms:'结果年龄 · ms',
  ready_ms:'源帧到就绪 · ms',lag_ms:'就绪到接受 · ms',queue_bytes:'队列 · B',
  isp_main_fps:'主路采集 · fps',isp_side_fps:'副路采集 · fps',
  probe_run_ms:'RKNN run · ms',probe_get_ms:'RKNN get · ms',probe_post_ms:'Post · ms',
  probe_wait_ms:'NPU wait · ms',probe_post_cpu_ms:'CPU post · ms',rga_pct:'RGA · %',
  probe_run_wait_ms:'Run wait · ms',probe_get_wait_ms:'Get wait · ms',
  probe_wait_calls:'Paired waits',probe_detect_max_ms:'Max detect · ms',
  probe_detect_ms:'Detect · ms',probe_infer_ms:'Inference · ms',probe_other_ms:'Other · ms',
  running_ms:'在核区间 · ms',offcpu_ms:'离核区间 · ms'
}
export const statistics=['mean','p50','p95','p99','max']
const finite=Number.isFinite
const natural=n=>Number.isSafeInteger(n) && n>=0
const check=(ok,message)=>{if(!ok)throw Error(message)}
function cell(s){
  if (s==='') return null
  check(/^-?\d+(?:\.\d+)?(?:e[+-]?\d+)?$/i.test(s) && finite(Number(s)),'CSV 中有无效数值')
  return Number(s)
}
export function describe(items){
  const v=items.filter(finite).sort((a,b)=>a-b)
  const n=v.length,rank=p=>n?v[Math.ceil(n*p/100)-1]:null
  return {n,missing:items.length-n,mean:n?v.reduce((a,b)=>a+b,0)/n:null,
    p50:rank(50),p95:rank(95),p99:rank(99),max:rank(100)}
}

function snapshots(lines){
  let headers=lines[0].split(',')
  const legacy=headers[0]==='time_utc' && headers.includes('completed_fps') &&
    headers.includes('main_fps') && headers.includes('rate_window_s') && !headers.includes('session')
  if (legacy) {
    const aliases=new Map(Object.entries({main_fps:'isp_main_fps',side_fps:'isp_side_fps',
      completed_fps:'main_fps',ready_to_accept_ms:'lag_ms',npu_pct:'npu_peak_pct',max_temp_c:'temp_max_c'}))
    headers=headers.map(x=>aliases.get(x)??x)
  }
  check((legacy || headers.slice(0,4).join(',')==='time_utc,session,seq,mono_ms') &&
    headers.includes('cpu_pct') && new Set(headers).size===headers.length,'需要 EdgeScope 导出的 CSV')
  const keys=Object.keys(fields).filter(k=>headers.includes(k) && !['running_ms','offcpu_ms'].includes(k))
  const sessions=new Map(), timeline=[], rows=[]
  for (const line of lines.slice(1)) {
    const cells=line.split(',')
    check(cells.length===headers.length && finite(Date.parse(cells[0])) &&
      (legacy || /^[\w.-]{1,64}$/.test(cells[1])),'无效的 CSV 列数、时间或会话')
    const offset=legacy?1:2
    const row=Object.fromEntries(headers.slice(offset).map((k,i)=>{
      const raw=cells[i+offset]
      return [k,k.endsWith('_ns')?raw||null:cell(raw)]
    }))
    if (!legacy) {
      const prev=sessions.get(cells[1])
      check(natural(row.seq) && row.seq>0 && natural(row.mono_ms) &&
        (!prev || (row.seq>prev.seq && row.mono_ms>prev.mono_ms)),'会话内采样乱序或重复')
      sessions.set(cells[1],row)
    }
    for (const k of keys) if (row[k]!==null) {
      check(k==='temp_max_c' || row[k]>=0,'指标不能为负数')
      check(!k.endsWith('_pct') || row[k]<=100,'百分比超过上限')
    }
    rows.push(row)
    const ns=[row.result_source_ns,row.result_ready_ns,row.result_accept_ns]
    if (!legacy && ns.some(x=>x!=null)) {
      check(ns.every(x=>/^\d{1,20}$/.test(x) && BigInt(x)<2n**64n),'结果时间戳与年龄不一致')
      const [s,r,a]=ns.map(BigInt)
      const ms=n=>Number(n)/1e6
      check(s<=r && r<=a && finite(row.age_ms) && Math.abs(ms(a-s)-row.age_ms)<=.00501,'结果时间戳与年龄不一致')
      timeline.push({session:cells[1],seq:row.seq,sourceNs:ns[0],readyNs:ns[1],acceptNs:ns[2],
        readyMs:ms(r-s),lagMs:ms(a-r),ageMs:ms(a-s)})
    }
  }
  return {kind:'samples',format:legacy?'s22':'edgescope',sessions:legacy?null:sessions.size,rows:rows.length,timeline,
    metrics:Object.fromEntries(keys.map(k=>[k,describe(rows.map(r=>r[k]))]))}
}

function switches(lines){
  const events=lines.map(x=>JSON.parse(x))
  const end=events.pop()
  check(end?.schema==='edgescope/trace-end/1' && end.events===events.length &&
    end.lost===0 && natural(end.threads) && end.threads>0 && end.threads<=64 &&
    ['target_exit','timeout','signal'].includes(end.reason),'追踪不完整或有丢失')
  const last=new Map(), timeline=[],pid=events[0]?.pid
  for (const e of events){
    check(e?.schema==='edgescope/switch/1' && e.pid===pid && natural(pid) && pid>0 &&
      natural(e.cpu) && natural(e.tid) && e.tid>0 && e.lost===0 &&
      /^\d{1,20}$/.test(e.start_ticks) && typeof e.mono_ns==='string' && /^\d{1,20}$/.test(e.mono_ns) &&
      ['in','out'].includes(e.direction),'无效调度记录')
    const key=e.tid+'/'+e.start_ticks
    const prev=last.get(key)
    if (prev) {
      const delta=BigInt(e.mono_ns)-BigInt(prev.mono_ns)
      check(delta>=0 && delta<=Number.MAX_SAFE_INTEGER && prev.direction!==e.direction,'线程事件乱序或丢失')
      timeline.push({tid:e.tid,cpu:prev.cpu,beginNs:prev.mono_ns,endNs:e.mono_ns,
        metric:prev.direction==='in'?'running_ms':'offcpu_ms',durationMs:Number(delta)/1e6})
    }
    last.set(key,e)
  }
  check(last.size<=end.threads,'线程数超过追踪范围')
  timeline.sort((a,b)=>Number(BigInt(a.beginNs)-BigInt(b.beginNs)))
  return {kind:'switches',threads:end.threads,rows:events.length,timeline,
    metrics:Object.fromEntries(['running_ms','offcpu_ms'].map(k=>[k,
      describe(timeline.filter(x=>x.metric===k).map(x=>x.durationMs))]))}
}

export const frameHeader='epoch,frame_seq,driver_sequence,buffer_index,buffer_flags,driver_timestamp_ns,dq_mono_ns,encode_done_mono_ns,input_return_mono_ns,qbuf_done_mono_ns,input_dmabuf,completed'
function frames(lines){
  check(lines[0]===frameHeader,'帧记录无效')
  const timeline=[],epochs=new Set()
  let last
  for(const line of lines.slice(1)){
    const row=line.split(',')
    check(row.length===12 && row.every(x=>/^\d{1,20}$/.test(x)&&BigInt(x)<=18446744073709551615n),'帧记录无效')
    const [epoch,seq,driver,,,stamp,dq,end,ret,q,shared,done]=row.map(BigInt)
    check([epoch,seq,driver].every(x=>x<=4294967295n)&&dq>0n&&shared<=1n&&done<=1n,'帧记录无效')
    if(last && epoch!==last.epoch){
      check(!epochs.has(epoch),'帧记录无效')
      last=null
    }
    epochs.add(epoch)
    if(last)check(seq>last.seq && dq>=last.dq,'帧记录无效')
    const contiguous=!!last && seq===last.seq+1n && driver===(last.driver+1n)%4294967296n
    if(done)check(end>=dq && q>=dq && (!shared || (ret>=end && q>=ret)),'帧记录无效')
    if(done && contiguous && last.end)check(end>=last.end,'帧记录无效')
    const ms=x=>Number(x)/1e6
    timeline.push({epoch:Number(epoch),seq:Number(seq),driver:Number(driver),completed:!!done,
      gap:!!last&&!contiguous,dqNs:String(dq),endNs:done?String(end):null,
      stampNs:stamp?String(stamp):null,returnNs:ret?String(ret):null,qbufNs:q?String(q):null,
      interval_ms:done&&contiguous&&last.end?ms(end-last.end):null,
      dq_interval_ms:contiguous?ms(dq-last.dq):null,
      process_ms:done?ms(end-dq):null,buffer_ms:done?ms(q-dq):null})
    last={epoch,seq,driver,dq,end:done?end:0n}
  }
  return {kind:'frames',sessions:epochs.size,rows:timeline.length,timeline,
    metrics:Object.fromEntries(['interval_ms','dq_interval_ms','process_ms','buffer_ms'].map(k=>[k,describe(timeline.map(p=>p[k]))]))}
}

function lockSpans(lines){
  const rows=lines.map(l=>JSON.parse(l)), end=rows.pop()
  const ns=x=>typeof x==='string'&&/^\d{1,20}$/.test(x)&&BigInt(x)<=18446744073709551615n
  check(end?.schema==='edgescope/lock-end/1' && end.count===rows.length && end.lost===0 &&
    natural(end.pid)&&end.pid>0,'追踪不完整或有丢失')
  const threads=new Set(),locks=new Map()
  for(const p of rows){
    check(p?.schema==='edgescope/lock/1'&&natural(p.tid)&&p.tid>0&&[p.lock,p.request,p.acquired,p.release].every(ns)&&
      BigInt(p.request)<=BigInt(p.acquired)&&BigInt(p.acquired)<=BigInt(p.release),'锁记录无效')
    threads.add(p.tid)
    if(!locks.has(p.lock))locks.set(p.lock,[])
    locks.get(p.lock).push(p)
  }
  const timeline=[],ms=x=>Number(x)/1e6
  for(const group of locks.values()){
    group.sort((a,b)=>Number(BigInt(a.acquired)-BigInt(b.acquired)))
    let previous=null
    for(const p of group){
      const a=BigInt(p.acquired), r=BigInt(p.request), end=BigInt(p.release)
      check(!previous || BigInt(previous.release)<=a,'锁记录无效')
      const overlap=previous && previous.tid!==p.tid && BigInt(previous.release)>r
      timeline.push({...p,wait_ms:ms(a-r),hold_ms:ms(end-a),previousOwner:overlap?previous.tid:null})
      previous=p
    }
  }
  timeline.sort((a,b)=>Number(BigInt(a.request)-BigInt(b.request)))
  return {kind:'locks',pid:end.pid,rows:timeline.length,threads:threads.size,timeline,
    metrics:Object.fromEntries(['wait_ms','hold_ms'].map(k=>[k,describe(timeline.map(x=>x[k]))]))}
}

const token=s=>typeof s==='string' && /^[A-Za-z0-9][A-Za-z0-9_.-]{0,63}$/.test(s)
const stamp=s=>typeof s==='string' && /^(0|[1-9]\d{0,19})$/.test(s) && BigInt(s)<=18446744073709551615n

function events(lines){
  const timeline=lines.map(l=>JSON.parse(l)), end=timeline.pop()
  const {session,source,clock}=timeline[0]
  const invalid='业务事件无效或不完整'
  check(token(session)&&token(source)&&clock==='monotonic'&&end?.schema==='edgescope/event-end/1'&&
    end.session===session&&end.source===source&&end.count===timeline.length&&end.lost===0,invalid)
  const series=new Map()
  let last=0n
  for(const [i,p] of timeline.entries()){
    check(p?.schema==='edgescope/event/1' && p.session===session&&p.source===source&&p.clock===clock&&
      p.seq===i+1&&stamp(p.mono_ns)&&BigInt(p.mono_ns)>=last&&token(p.name)&&
      (p.id===undefined||token(p.id)),invalid)
    last=BigInt(p.mono_ns)
    check(p.type==='event'?token(p.id)&&p.value===undefined&&p.unit===undefined:
      (['counter','gauge'].includes(p.type)&&token(p.unit)&&
        (p.type==='gauge'?finite(p.value):natural(p.value))),invalid)
    const key='app.'+p.name
    if(!series.has(key))series.set(key,{unit:p.unit,type:p.type,values:[]})
    const s=series.get(key)
    check(series.size<=128&&s.unit===p.unit&&s.type===p.type&&
      (p.type!=='counter'||p.value>=(s.values.at(-1)??0)),invalid)
    s.values.push(p.type==='event'?1:p.value)
  }
  const metrics={},units={},types={}
  for(const [key,s] of series){
    metrics[key]=describe(s.type==='event'?[s.values.length]:s.values)
    units[key]=s.unit??'events'
    types[key]=s.type
  }
  return {kind:'events',session,source,clock,rows:timeline.length,sessions:1,timeline,metrics,units,types}
}

export function parse(text){
  check(typeof text==='string' && text.length<=16*1024*1024,'记录文件超过 16 MiB')
  const lines=text.trim().split(/\r?\n/)
  check(lines.length>1 && lines.length<=100001,'需要 1 到 100000 条数据')
  if(lines[0]==='seq,offset_ms,phase,hit,score,streak,pre_seq,decision0,decision1')return phases(lines.slice(1))
  if(lines[0].startsWith('epoch,frame_seq,'))return frames(lines)
  if(lines[0].startsWith('{')){
    const first=JSON.parse(lines[0])
    if(first.schema==='edgescope/lock/1')return lockSpans(lines)
    if(first.schema==='edgescope/event/1')return events(lines)
  }
  return lines[0].startsWith('{')?switches(lines):snapshots(lines)
}

function differences(a,b){
  check(a.kind===b.kind,'两组需要相同记录类型')
  const delta={}
  for (const [name,A] of Object.entries(a.metrics)) {
    const B=b.metrics[name]
    if (!B) continue
    if(a.kind==='events')check(a.units[name]===b.units[name]&&a.types[name]===b.types[name],'业务事件单位或类型不同')
    delta[name]={}
    for(const stat of statistics) {
      const x=A[stat], y=B[stat]
      const change=finite(x)&&finite(y)?y-x:null
      delta[name][stat]={change,percent:change!==null && x!==0?100*change/Math.abs(x):null}
    }
  }
  return delta
}

function assess(a,b,delta,rule){
  const {metric,stat,direction,limit,min}=rule
  const known=typeof metric==='string' && (Object.hasOwn(fields,metric)||
    (a.kind==='events'&&metric.startsWith('app.')&&token(metric.slice(4))))
  check(known && statistics.includes(stat) && ['higher','lower'].includes(direction) &&
    finite(limit) && limit>=0 && natural(min) && min>0,'比较规则或指标无效')
  const samples=[a.metrics[metric]?.n??0,b.metrics[metric]?.n??0]
  const percent=delta[metric]?.[stat].percent??null
  const regression=percent===null?null:(direction==='higher'?-percent:percent)
  const reason=!Object.hasOwn(delta,metric)?'missing':Math.min(...samples)<min?'samples':
    a.metrics[metric][stat]===0?'zero':!finite(regression)?'invalid':null
  const verdict=reason?'insufficient':regression>limit?'fail':'pass'
  return {rule,samples,regression,reason,verdict}
}

export function compare(a,b,rule=null){
  const delta=differences(a,b)
  if(rule)return {delta,...assess(a,b,delta,rule)}
  check(Object.keys(delta).length>0,'没有可比较的指标')
  return {delta}
}

export function compareAll(a,b,rules){
  check(Array.isArray(rules)&&rules.length>0&&rules.length<=32,'比较规则或指标无效')
  const delta=differences(a,b),used=new Set()
  const results=rules.map(rule=>{
    const r=assess(a,b,delta,rule)
    const id=rule.metric+':'+rule.stat
    check(!used.has(id),'同一指标和统计量只能指定一次')
    used.add(id)
    return r
  })
  const verdict=results.some(r=>r.verdict==='fail')?'fail':
    results.some(r=>r.verdict==='insufficient')?'insufficient':'pass'
  return {delta,results,verdict}
}

// A burst extends its tail while keeping a finite incident size.
export class FrameWatch {
  constructor(limit=40,before=8,after=8){
    check(finite(limit)&&limit>0&&[before,after].every(v=>natural(v)&&v<=256),'异常阈值或窗口无效')
    Object.assign(this,{limit,before,after,prior:[],active:null})
  }
  flush(reason='eof'){
    const incident=this.active
    this.active=null
    if(reason!=='complete' && reason!=='capacity')this.prior=[]
    return incident?{...incident,stop:reason,truncatedAfter:reason!=='complete'}:null
  }
  push(p){
    const emitted=[]
    const finish=why=>{const out=this.flush(why);if(out)emitted.push(out)}
    if(this.last && (p.epoch!==this.last.epoch||p.seq!==this.last.seq+1||p.gap))finish('boundary')
    this.last=p
    const trigger=p.interval_ms>this.limit
    if(trigger&&!this.active){
      this.active={thresholdMs:this.limit,epoch:p.epoch,first:p.seq,frames:this.prior.slice(),
        truncatedBefore:this.prior.length<this.before,triggers:[]}
    }
    const a=this.active
    if(a){
      a.frames.push(p)
      if(trigger){a.triggers.push(p.seq);this.left=this.after}
      else this.left--
      if(!this.left)finish('complete')
      else if(a.frames.length>=1024)finish('capacity')
    }
    this.prior.push(p)
    if(this.prior.length>this.before)this.prior.shift()
    return emitted
  }
}

export function incidents(data,limit){
  const watch=new FrameWatch(limit), windows=[]
  for(const p of data.timeline) windows.push(...watch.push(p))
  const tail=watch.flush()
  if(tail)windows.push(tail)
  return windows
}

// Match verified source instants against closed visibility intervals. Earliest
// deadline first gives maximum cardinality for points vs intervals.
export function replay(truth,data){
  const bad='标注或交付记录无效'
  check(truth?.schema==='edgescope/labels/1'&&data.kind==='events'&&truth.clock===data.clock&&
    truth.session===data.session&&truth.source===data.source&&truth.complete===true&&
    Array.isArray(truth.labels)&&truth.labels.length<=4096,bad)
  const ids=new Set(), labels=truth.labels.map(p=>{
    check(token(p?.id)&&!ids.has(p.id)&&stamp(p.start_ns)&&stamp(p.end_ns)&&
      BigInt(p.start_ns)<=BigInt(p.end_ns),bad)
    ids.add(p.id)
    return {id:p.id,start:BigInt(p.start_ns),end:BigInt(p.end_ns)}
  }).sort((a,b)=>Number(a.end-b.end))
  const seen=new Set(), delivered=[],unverified=[],matched=[],extra=[]
  for(const p of data.timeline){
    if(p.name!=='delivery')continue
    check(p.type==='event' && !seen.has(p.id) && typeof p.verified==='boolean' &&
      stamp(p.source_ns)&&BigInt(p.source_ns)<=BigInt(p.mono_ns),bad)
    seen.add(p.id)
    if(!p.verified){unverified.push(p.id);continue}
    delivered.push({id:p.id,t:BigInt(p.source_ns)})
  }
  check(delivered.length<=4096,bad)
  delivered.sort((a,b)=>Number(a.t-b.t))
  for(const p of delivered){
    const idx=labels.findIndex(x=>x.start<=p.t&&p.t<=x.end)
    if(idx<0)extra.push(p.id)
    else matched.push({label:labels.splice(idx,1)[0].id,delivery:p.id})
  }
  return {session:data.session,source:data.source,matched,unverified,extra,missed:labels.map(x=>x.id),
    recall:ids.size?matched.length/ids.size:null,precision:delivered.length?matched.length/delivered.length:null}
}

export function phases(lines){
  const bad='相位回放记录无效'
  const rows=lines.map(l=>l.split(','))
  const tracks=[{id:0,opens:[],preroll:0},{id:1,opens:[],preroll:0}]
  let last=-1,offset=-1
  for(const row of rows){
    const [seq,t,phase,hit,score,streak,pre,a,b]=row.map(cell)
    check(row.length===9&&natural(seq)&&seq>last&&finite(t)&&t>=offset&&
      phase===seq%2&&[0,1].includes(hit)&&finite(score)&&natural(streak)&&
      Number.isSafeInteger(pre)&&natural(a)&&natural(b),bad)
    last=seq
    offset=t
    for(const x of tracks){
      const decision=x.id?b:a
      if(decision===1)x.opens.push(seq)
      if(decision===5)x.preroll++
    }
  }
  return {kind:'phases',rows:rows.length,sessions:1,timeline:[],tracks,
    metrics:{even_opens:describe([tracks[0].opens.length]),odd_opens:describe([tracks[1].opens.length])}}
}
