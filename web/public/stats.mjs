// Shared by the offline browser page and Node CLI. No filesystem or network here.
export const fields={
  cpu_pct:'CPU · %',memory_pct:'内存 · %',npu_peak_pct:'NPU · %',temp_max_c:'最高温度 · °C',
  rx_KiB_s:'接收 · KiB/s',tx_KiB_s:'发送 · KiB/s',read_KiB_s:'读 · KiB/s',write_KiB_s:'写 · KiB/s',
  main_fps:'主路处理 · fps',accepted_hz:'检测接受 · Hz',age_ms:'结果年龄 · ms',
  ready_ms:'源帧到就绪 · ms',lag_ms:'就绪到接受 · ms',queue_bytes:'队列 · B',
  isp_main_fps:'主路采集 · fps',isp_side_fps:'副路采集 · fps',
  probe_run_ms:'RKNN run · ms',probe_get_ms:'RKNN get · ms',probe_post_ms:'Post · ms',
  probe_wait_ms:'NPU wait · ms',probe_post_cpu_ms:'CPU post · ms',rga_pct:'RGA · %',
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

export function parse(text){
  check(typeof text==='string' && text.length<=16*1024*1024,'记录文件超过 16 MiB')
  const lines=text.trim().split(/\r?\n/)
  check(lines.length>1 && lines.length<=100001,'需要 1 到 100000 条数据')
  return lines[0].startsWith('{')?switches(lines):snapshots(lines)
}

export function compare(a,b,rule=null){
  check(a.kind===b.kind,'两组需要相同记录类型')
  const delta={}
  for (const [name,A] of Object.entries(a.metrics)) {
    const B=b.metrics[name]
    if (!B) continue
    delta[name]={}
    for(const stat of statistics) {
      const x=A[stat], y=B[stat]
      const change=finite(x)&&finite(y)?y-x:null
      delta[name][stat]={change,percent:change!==null && x!==0?100*change/Math.abs(x):null}
    }
  }
  if(!rule) return {delta}
  const {metric,stat,direction,limit,min}=rule
  check(Object.hasOwn(delta,metric) && statistics.includes(stat) && ['higher','lower'].includes(direction) &&
    finite(limit) && limit>=0 && natural(min) && min>0,'比较规则或指标无效')
  const {percent}=delta[metric][stat]
  const enough=Math.min(a.metrics[metric].n,b.metrics[metric].n)>=min
  const regression=percent===null?null:(direction==='higher'?-percent:percent)
  const verdict=!enough || !finite(regression)?'insufficient':regression>limit?'fail':'pass'
  return {delta,rule,regression,verdict}
}
