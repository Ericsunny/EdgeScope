// One evrec capture per call. Keep timestamps in the producer's monotonic domain.
export const limit = 4 * 1024 * 1024
const maxRows = 4096
const mainFields = 'epoch,frame_seq,driver_sequence,buffer_index,buffer_flags,driver_timestamp_ns,dq_mono_ns,encode_done_mono_ns,input_return_mono_ns,qbuf_done_mono_ns,input_dmabuf,completed'
const sideFields = 'generation,packet_generation,driver_seq,stamp_ns,epoch,frame_seq,apply_ns,hit,score,result,ready_ns,policy,dq_ns,scale_done_ns,qbuf_ns,cpu_ns,serial,skipped,dq_total,q_total,driver_breaks,send_lost,restart'
const policies = ['fifo','latest','latest15','deadline100']
const decisions = ['accepted','generation','age','order','unmatched','timestamp','clock']
const maxTime = (1n << 63n) - 1n
function check(ok, message) {
  if (!ok) throw Error(message)
}
function unsigned(v, key, max = 4294967295) {
  check(/^[0-9]{1,20}$/.test(v), key+' must be an unsigned integer')
  const n = BigInt(v)
  check(n <= max, key+' out of range')
  return typeof max === 'bigint' ? n : Number(n)
}
function field(key, v) {
  if (key==='cpu_ns') return unsigned(v,key,(1n<<64n)-1n)
  if (key.endsWith('_ns')) return unsigned(v,key,maxTime)
  if (key==='policy' || key==='result') {
    check((key==='policy'?policies:decisions).includes(v),'invalid '+key)
    return v
  }
  if (key==='score') {
    check(/^-?\d{1,12}(\.\d{1,12})?$/.test(v),'invalid score')
    return Number(v)
  }
  if (['serial','skipped','dq_total','q_total','driver_breaks','send_lost'].includes(key))
    return unsigned(v,key,Number.MAX_SAFE_INTEGER)
  return unsigned(v,key,['hit','restart','input_dmabuf','completed'].includes(key)?1:4294967295)
}
function csv(text, schema, name) {
  check(typeof text==='string' && text.length<=limit,name+': too large or absent')
  check(text.endsWith('\n'),name+': missing final newline (possible truncation)')
  const lines=text.replace(/^\uFEFF/,'').replaceAll('\r\n','\n').slice(0,-1).split('\n',maxRows+2)
  const keys=lines.shift().split(',')
  check(lines.length<=maxRows,name+': exceeds 4096 rows, check rotation')
  const missing=schema.split(',').filter(k=>!keys.includes(k))
  check(!missing.length,name+': missing columns '+missing.join(','))
  check(keys.length===schema.split(',').length,name+': duplicate or unrecognized columns')
  return lines.map((line,i)=>{
    const cells=line.split(',')
    const at=name+':'+(i+2)
    check(cells.length===keys.length,at+' truncated or malformed row')
    const r={line:i+2}
    try { keys.forEach((key,j)=>{r[key]=field(key,cells[j])}) }
    catch(e) { throw Error(at+' '+e.message) }
    return r
  })
}

// Bound compressed and expanded data before decoding. Shared by File and node:buffer Blob.
export async function readInput(file, name) {
  check(file && file.size<=limit,name+': input exceeds 4 MiB')
  const [a,b]=new Uint8Array(await file.slice(0,2).arrayBuffer())
  let stream=file.stream()
  if (a===31 && b===139) stream=stream.pipeThrough(new DecompressionStream('gzip'))
  const reader=stream.getReader(), decoder=new TextDecoder('utf-8',{fatal:true})
  let size=0,text=''
  try {
    for (;;) {
      const {done,value}=await reader.read()
      if (done) break
      size+=value.length
      check(size<=limit,'expanded input exceeds 4 MiB')
      text+=decoder.decode(value,{stream:true})
    }
    return text+decoder.decode()
  } catch(e) {
    await reader.cancel().catch(()=>{})
    throw Error(name+': cannot decode input (check gzip/UTF-8): '+e.message)
  }
}

function checkMeta(text,rows) {
  const m=JSON.parse(text)
  check(m?.schema===1 && m.clock==='CLOCK_MONOTONIC','meta: incompatible schema/clock')
  check(m.truncated===false && m.write_error===false,'meta: truncated or write_error')
  check(m.seen===rows.length && m.stored===m.seen && m.completed_total===m.seen &&
    Number.isSafeInteger(m.capacity) && m.capacity>=m.stored && m.capacity<=maxRows &&
    Number.isSafeInteger(m.epochs) && m.epochs>=rows.at(-1).epoch,'meta: main count/epoch/capacity mismatch')
}

function validateMain(rows,warnings) {
  const index=new Map(),frames=new Set()
  let prev
  for (const m of rows) {
    const {epoch,frame_seq,driver_sequence:driver,driver_timestamp_ns:stamp,dq_mono_ns:dq,
      encode_done_mono_ns:enc,input_return_mono_ns:ret,qbuf_done_mono_ns:q}=m
    const at='main:'+m.line+' '
    check(m.completed && epoch,at+'incomplete frame or invalid epoch')
    check((m.buffer_flags & 0xe000)===0x2000,at+'driver clock is not MONOTONIC')
    const buffer_error=!!(m.buffer_flags & 0x40)
    if (buffer_error) warnings.push(at+'V4L2_BUF_FLAG_ERROR on '+epoch+':'+driver+' (buffer_flags='+m.buffer_flags+')')
    check(stamp>0n && stamp<=dq && (m.input_dmabuf ?
      dq<=enc && enc<=ret && ret<=q : dq<=q && q<=enc && ret===0n),at+'clock/order of main stages')
    const key=epoch+'/'+driver, seqKey=epoch+'/'+frame_seq
    check(!index.has(key) && !frames.has(seqKey),at+'duplicate main identity')
    if (prev) {
      check(epoch>=prev.epoch && stamp>prev.stamp_ns && dq>=prev.dq_ns,at+'main clock or epoch went backwards')
      if (epoch===prev.epoch) {
        const step=(driver-prev.driver_seq)>>>0
        check(step>0 && step<0x80000000,at+'out of order driver_sequence')
        if (step!==1) warnings.push(at+'driver sequence gap '+(step-1))
        if (((frame_seq-prev.frame_seq)>>>0)!==1) warnings.push(at+'frame_seq discontinuity')
      }
    }
    const row={epoch,frame_seq,driver_seq:driver,stamp_ns:stamp,dq_ns:dq,encode_ns:enc,
      returned_ns:ret,qbuf_ns:q,buffer_index:m.buffer_index,dmabuf:m.input_dmabuf,
      buffer_flags:m.buffer_flags,buffer_error,hold_ns:q-dq,status:'unobserved'}
    frames.add(seqKey)
    index.set(key,row)
    prev=row
  }
  return index
}

function validateSide(rows,warnings) {
  let last,accepted
  const workers=new Map()
  const identities=new Set()
  for (const r of rows) {
    const at='side:'+r.line+' ', key=r.packet_generation+'/'+r.serial
    check(r.generation && r.packet_generation && r.serial,at+'invalid generation/serial')
    check(!identities.has(key),at+'duplicate packet generation/serial')
    identities.add(key)
    check((r.generation!==r.packet_generation)===(r.result==='generation'),at+'generation/result mismatch')
    check(r.stamp_ns>0n || ['age','generation'].includes(r.result),at+'missing source stamp')
    check(r.dq_ns>0n && r.stamp_ns<=r.dq_ns && r.dq_ns<=r.scale_done_ns &&
      r.scale_done_ns<=r.qbuf_ns && r.qbuf_ns<=r.ready_ns && r.ready_ns<=r.apply_ns,
      at+'side clock/order')
    check(r.dq_total===r.q_total && r.dq_total>=r.serial+r.skipped,at+'inconsistent DQ/Q counters')
    if (r.result==='accepted') {
      if (accepted && accepted.generation===r.generation && accepted.epoch===r.epoch)
        check(r.stamp_ns>accepted.stamp_ns,at+'duplicate or out of order accepted source')
      accepted=r
    }
    if (!last && r.serial>1) warnings.push(at+'first serial is '+r.serial+' (check rotation or loss)')
    if (last) check(r.generation>=last.generation && r.apply_ns>=last.apply_ns,
      at+'generation or decision clock went backwards')
    // A worker loops only after ready + send. Parent-side apply can arrive later.
    const prior=workers.get(r.packet_generation)
    if (prior) {
      check(r.dq_ns>=prior.ready_ns,at+'worker DQ before previous ready in packet_generation '+r.packet_generation)
      const step=r.serial-prior.serial
      check(step>0 && r.dq_total>=prior.dq_total+step+r.skipped &&
        r.driver_breaks>=prior.driver_breaks && r.send_lost>=prior.send_lost,
        at+'out of order packet or inconsistent counters')
      if (step===1) check(r.dq_total-prior.dq_total===1+r.skipped && r.send_lost===prior.send_lost,
        at+'inconsistent counters for consecutive packets')
      if (step!==1) warnings.push(at+'serial gap '+(step-1)+' (send_lost delta '+(r.send_lost-prior.send_lost)+')')
      if (r.driver_breaks!==prior.driver_breaks) warnings.push(at+'driver_breaks increased')
    }
    workers.set(r.packet_generation,r)
    last=r
  }
}

function bounds(options) {
  let {from,to,observed}=options
  if (observed!=null) {
    check(from==null && to==null,'choose observed.json or explicit window')
    const o=JSON.parse(observed,(key,v,context)=>{
      if ((key==='t0'||key==='t1') && typeof v==='number') {
        check(context?.source || Number.isSafeInteger(v),'quote observed times to preserve ns')
        return context?.source ?? String(v)
      }
      return v
    })
    from=o?.result?.t0
    to=o?.result?.t1
    check(from!=null && to!=null,'observed: missing result.t0/t1')
  }
  if (from==null && to==null) return {}
  check(from!=null && to!=null,'provide both source window boundaries')
  for (const x of [from,to]) check(typeof x!=='number' || Number.isSafeInteger(x),'use decimal ns strings')
  const t0=unsigned(from,'from',maxTime),t1=unsigned(to,'to',maxTime)
  check(t0<t1,'empty or reversed source window')
  return {t0,t1}
}

function tailNs(value) {
  const s=String(value)
  check(/^\d{1,9}(\.\d{1,6})?$/.test(s),'tail-ms must be decimal milliseconds (up to 6 decimal places)')
  const [whole,fraction='']=s.split('.')
  return BigInt(whole)*1000000n+BigInt(fraction.padEnd(6,'0'))
}

const identity=m=>({epoch:m.epoch,frame_seq:m.frame_seq,driver_seq:m.driver_seq,stamp_ns:m.stamp_ns})

// A skipped count belongs to the *following* packet. Only identify missing
// source frames when both endpoints and all continuity checks agree.
function explainSkip(before,r,index) {
  if (!before || !r.skipped || r.policy==='fifo' || before.policy!==r.policy ||
      before.result!=='accepted' || before.epoch!==r.epoch ||
      before.generation!==r.generation || r.serial!==before.serial+1 ||
      r.driver_breaks!==before.driver_breaks || r.send_lost!==before.send_lost ||
      r.dq_total-before.dq_total!==r.skipped+1 ||
      ((r.driver_seq-before.driver_seq)>>>0)!==r.skipped+1) return
  for (let i=1;i<=Math.min(r.skipped,index.size);i++) {
    const m=index.get(r.epoch+'/'+((before.driver_seq+i)>>>0))
    if (!m || m.stamp_ns<=before.stamp_ns || m.stamp_ns>=r.stamp_ns ||
        m.status!=='unobserved') continue
    m.status='skipped'
    m.skip={policy:r.policy,generation:r.generation,reported_by_serial:r.serial}
  }
}

// Range search in the complete capture. A selected result can become ready
// during a later hold whose source falls outside the requested window.
function holders(frames,results) {
  const active=new Set()
  let i=0
  for (const r of [...results].sort((a,b)=>a.ready_ns<b.ready_ns?-1:a.ready_ns>b.ready_ns?1:0)) {
    while(i<frames.length && frames[i].dq_ns<=r.ready_ns) active.add(frames[i++])
    for (const f of active) if (f.qbuf_ns<=r.ready_ns) active.delete(f)
    check(active.size<=64,'excessive concurrent main holds, check clocks')
    r.holders=[...active].map(identity)
  }
}

export function analyzeFrames(main,side,options={}) {
  const {t0,t1}=bounds(options), threshold=tailNs(options.tailMs??10)
  const radius=unsigned(String(options.context??2),'context',64)
  const warnings=[]
  const raw=csv(main,mainFields,'main'),packets=csv(side,sideFields,'side')
  check(raw.length,'main: no source frames')
  if (options.meta!=null) checkMeta(options.meta,raw)
  else warnings.push('main metadata absent: completeness unverified')
  if (raw.length===maxRows && options.meta==null) throw Error('main at capacity: require .meta to exclude truncation')
  if (packets.length===maxRows) warnings.push('side at rotation limit: check for additional segments')
  if (!packets.length) warnings.push('no side rows')
  const index=validateMain(raw,warnings),frames=[...index.values()]
  validateSide(packets,warnings)
  const inside=t=>t0==null || (t>=t0 && t<t1)
  const selected=frames.filter(m=>inside(m.stamp_ns))
  check(selected.length,'no main sources in window')
  if (t0!=null && (t0<frames[0].stamp_ns || t1>frames.at(-1).stamp_ns))
    warnings.push('window touches capture boundary: coverage beyond recorded sources unknown')
  const rejected=[],unscoped_rejections=[],results=[]
  let prev
  for (const r of packets) {
    const at='side:'+r.line+' '
    if (r.result!=='accepted') {
      // For a rejection, the recorded epoch/frame_seq describe a lookup slot.
      // Never assign it to a frame, even if its numbers look plausible.
      if (!r.stamp_ns) {
        unscoped_rejections.push(r)
        warnings.push(at+r.result+' rejection without source stamp: excluded from window counts')
      } else if (inside(r.stamp_ns)) rejected.push(r)
      prev=r
      continue
    }
    const m=index.get(r.epoch+'/'+r.driver_seq)
    check(m && m.stamp_ns===r.stamp_ns && m.frame_seq===r.frame_seq,
      at+'accepted source mismatch (epoch, driver, stamp or frame_seq)')
    check(m.status==='unobserved',at+'duplicate accepted source or skip conflict')
    check(m.dq_ns<=r.apply_ns && r.apply_ns-r.stamp_ns<=200000000n,
      at+'impossible accepted age or main DQ')
    explainSkip(prev,r,index)
    prev=r
    m.status='accepted'
    m.result={...r,age_ns:r.apply_ns-r.stamp_ns,source_to_dq_ns:r.dq_ns-r.stamp_ns,
      hold_ns:r.qbuf_ns-r.dq_ns,scale_ns:r.scale_done_ns-r.dq_ns,return_ns:r.qbuf_ns-r.scale_done_ns,
      qbuf_to_ready_ns:r.ready_ns-r.qbuf_ns,source_to_ready_ns:r.ready_ns-r.stamp_ns,
      lag_ns:r.apply_ns-r.ready_ns,tail:r.apply_ns-r.ready_ns>=threshold}
    results.push(m.result)
  }
  if (!results.length) warnings.push('no accepted keys: capture pairing unverified')
  holders(frames,results)
  const groups={during_hold:{count:0,tail:0},outside_hold:{count:0,tail:0}}
  const stats={N:selected.length,V:0,skipped:0,unobserved:0,rejected:rejected.length,
    rejection_reasons:{},...groups}
  const tails=[]
  for (const r of rejected) stats.rejection_reasons[r.result]=(stats.rejection_reasons[r.result]??0)+1
  for (const m of selected) {
    if (!m.result) { stats[m.status]++;continue }
    stats.V++
    const r=m.result, group=r.holders.length?groups.during_hold:groups.outside_hold
    group.count++
    if (r.tail) { group.tail++;tails.push(identity(m)) }
  }
  const include=new Set()
  if (options.focus!=null || options.tailsOnly) {
    check(!(options.focus!=null && options.tailsOnly),'choose focus or tails-only')
    for (let i=0;i<frames.length;i++) {
      const m=frames[i]
      if (!inside(m.stamp_ns) || !(options.tailsOnly ? m.result?.tail :
          options.focus===m.epoch+':'+m.driver_seq)) continue
      for (const n of frames.slice(Math.max(0,i-radius),i+radius+1))
        if (m.epoch===n.epoch) include.add(n)
    }
    check(include.size,'no matching focus or tail in window')
  } else for (const m of selected) include.add(m)
  const context=new Set()
  for (const m of include) if (m.result && inside(m.stamp_ns))
    for (const h of m.result.holders) context.add(index.get(h.epoch+'/'+h.driver_seq))
  const view=frames.filter(f=>include.has(f)||context.has(f)).map(m=>{
    if (include.has(m) && inside(m.stamp_ns)) return m
    const {result,...hold}=m
    return {...hold,context_only:true}
  })
  return {schema:'edgescope/frame-pair/1',window:{t0,t1},tail_ns:threshold,stats,warnings,tails,
    scope:{focus:options.focus??null,tails_only:!!options.tailsOnly,context:radius},
    frames:view,rejected,unscoped_rejections}
}

export const reportJSON=report=>JSON.stringify(report,(_,v)=>typeof v==='bigint'?String(v):v,2)
