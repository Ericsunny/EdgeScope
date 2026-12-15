import {readdirSync} from 'node:fs'
import {join} from 'node:path'

const finite=Number.isFinite
const ms=x=>finite(x)?Math.round(x*1000)/1000:null
const delta=(a,b)=>finite(a)&&finite(b)?(a-b)*1e3:null
const lines=s=>s.replace(/^\uFEFF/,'').trim().split(/\r?\n/)
function requireData(ok,why){if(!ok)throw Error('timeline: '+why)}
function csv(s){
  const [head,...rows]=lines(s), names=head.split(',')
  return rows.map(row=>{
    const values=row.split(',')
    requireData(names.length===values.length,'invalid measurement CSV')
    return Object.fromEntries(names.map((key,i)=>[key,key==='sack'?values[i]:values[i]===''?null:Number(values[i])]))
  })
}
export function ranks(list){
  const x=list.filter(finite).sort((a,b)=>a-b)
  const at=p=>ms(x[Math.ceil(x.length*p)-1])
  return {valid:x.length,total:list.length,p50:at(.5),p95:at(.95),p99:at(.99),max:at(1)}
}

// The smallest RTT bounds the midpoint estimate at each anchor. Never extrapolate.
export function clocks(groups){
  const points=[]
  for(const samples of groups){
    const best=samples.filter(([a,b,c])=>[a,b,c].every(Number.isSafeInteger)&&c>=a)
      .sort(([a,,c],[x,,z])=>(c-a)-(z-x))[0]
    if(best){
      const [a,b,c]=best
      points.push({board:b/1e9,offset:((a+c)/2-b)/1e9,error_ms:(c-a)/2e6})
    }
  }
  points.sort((a,b)=>a.board-b.board)
  function project(t){
    const i=points.findIndex((p,j)=>j>0&&p.board>=t)
    if(i<1||t<points[0].board)return null
    const a=points[i-1],b=points[i]
    if(b.board===a.board)return null
    return {pc:t+a.offset+(b.offset-a.offset)*(t-a.board)/(b.board-a.board),
      error_ms:Math.max(a.error_ms,b.error_ms)}
  }
  return {points,project}
}
export function elapsed(stop,start){
  const d=delta(stop,start?.pc)
  return finite(d)&&d>start.error_ms?d:null
}
function stall(row,rate){
  const show=row.displayMs>2*1000/30, receive=row.recvGap>2*1000/30
  const signs=[show&&'display',receive&&'receive',row.decodeMs>2*1000/30&&'decode',
    row.missing>0&&'source-gap',row.damaged&&'incomplete',row.tcp===true&&'possible-tcp'].filter(Boolean)
  return {at_s:ms(row.t),rtp90:row.rtp90,source_missing:row.missing,skip:row.skip??null,
    evict:row.evict??null,rtp_gap:row.seqGap??null,complete:row.complete??null,
    tcp_blocking:row.tcp??null,take_to_send_ms:ms(row.sendWindow),receive_gap_ms:ms(row.recvGap),decode_gap_ms:ms(row.decGap),
    decode_ms:ms(row.decodeMs),display_sync_ms:ms(row.displayMs),endpoint_gap_ms:ms(row.gap),
    hold_ms:row.endpoint&&row.endpoint!=='display'?null:ms(row.gap),
    bytes:row.bytes,key:row.key,serialization_scale_ms:rate>0?ms(8e-3*row.bytes/rate):null,
    evidence:signs,classification:signs.length>1?'mixed':signs[0]??'unknown'}
}

// Times in seconds, gaps in milliseconds. A valid observed end is required to
// extend the last hold. The previous image may predate the phase boundary.
export function phase(rows,lo,hi,bytes=[],observedEnd=rows.at(-1)?.t){
  requireData(finite(lo)&&finite(hi)&&hi>lo&&hi-lo<=3600,'bad window')
  const inside=v=>v.t>=lo&&v.t<hi
  const x=rows.filter(inside), stream=bytes.filter(inside), ages=[]
  const rate=stream.length>1&&stream.at(-1).t>stream[0].t?
    8e-6*(stream.at(-1).b-stream[0].b)/(stream.at(-1).t-stream[0].t):null
  let j=-1,hold=null
  for(let k=0;k<Math.round((hi-lo)*100);k++){
    const t=lo+k/100
    while(j+1<rows.length&&rows[j+1].t<=t)j++
    const r=rows[j]
    ages.push(r&&t<=observedEnd&&finite(r.age)?r.age+delta(t,r.t):null)
  }
  for(const [i,r] of rows.entries()){
    const overlap=Math.min(hi,rows[i+1]?.t??observedEnd)-Math.max(lo,r.t)
    if(overlap>0)hold=Math.max(hold??0,overlap*1000)
  }
  return {window_s:[lo,hi],frames:x.length,age_ms:ranks(x.map(r=>r.age)),
    decode_age_ms:ranks(x.map(r=>r.decodeAge)),onscreen_ms:ranks(ages),longest_hold_ms:ms(hold),
    socket_mbps:ms(rate),source_missing:x.reduce((s,r)=>s+r.missing,0),
    corrupt:x.filter(r=>r.damaged).length,display_errors:x.filter(r=>r.displayError).length,
    stalls:x.filter(r=>r.gap>2000/30).map(r=>stall(r,rate))}
}
export function recovery(rows,lo,hi,p99){
  const x=rows.filter(r=>r.t>=lo&&r.t<hi)
  const budget=finite(p99)?p99+1000/30:null
  let recovered=null
  for(let i=0;budget!==null&&i<x.length&&x[i].t+1<=x.at(-1).t;i++){
    let j=i
    while(j<x.length&&x[j].t<=x[i].t+1&&!x[j].damaged&&finite(x[j].age)&&x[j].age<=budget&&
          (j===i||x[j].gap<=2000/30))j++
    if(j-i>=28&&x[j]?.t>x[i].t+1&&x[i].t+1-x[j-1].t<=2/30){recovered=ms(x[i].t-lo);break}
  }
  return {age_budget_ms:ms(budget),recovery_s:recovered}
}
function legacy(get,files){
  const p=JSON.parse(get('phases.json'))
  const samples=files.filter(f=>/^clock-[\w-]+\.json$/.test(f)).map(f=>JSON.parse(get(f)))
  const origin=samples[0]?.origin_ms
  const cal=clocks(samples.filter(c=>c.origin_ms===origin&&c.flags===1&&c.offset===0).map(c=>c.samples))
  const panel=[[],[]]
  for(const block of get('panel.log').split('rkcammon |').slice(1)){
    const mono=block.match(/mono ([\d.]+) s/)
    const pc=mono&&cal.project(+mono[1])
    if(!pc||pc.pc-p.start<0||pc.pc-p.start>=p.recovery_s[1])continue
    for(const [,id,skip,evict,q] of block.matchAll(/c([01]) PLAY\s+ring .*?\s+skip (\d+)\s+evict (\d+)\s+TCP Send-Q (\d+) B/g))
      panel[id].push({skip:+skip,evict:+evict,send_q:+q})
  }
  function client(name,id){
    const socket=csv(get(name+'-socket.csv')).map(r=>({t:r.pc_s-p.start,b:r.total_read_bytes}))
    const input=csv(get(name+'.csv'))
    const rows=input.map((r,i)=>{
      const prev=input[i-1], src=cal.project(origin/1000+r.rtp90/90000)
      requireData([r.packet_done_s,r.decoded_s,r.presented_s,r.rtp90].every(finite)&&
        (!prev||r.presented_s>=prev.presented_s&&r.rtp90>=prev.rtp90),'unordered legacy samples')
      const bad=r.dwm_status!==0||!!r.corrupt
      return {t:r.presented_s-p.start,age:bad?null:elapsed(r.presented_s,src),
        decodeAge:r.corrupt?null:elapsed(r.decoded_s,src),gap:delta(r.presented_s,prev?.presented_s),
        decGap:delta(r.decoded_s,prev?.decoded_s),recvGap:delta(r.packet_done_s,prev?.packet_done_s),
        displayMs:bad?null:delta(r.presented_s,r.decoded_s),decodeMs:delta(r.decoded_s,r.packet_done_s),
        missing:prev?Math.max(0,Math.round((r.rtp90-prev.rtp90)/3000)-1):0,rtp90:r.rtp90,
        seqGap:r.seq_gap-(prev?.seq_gap??0),damaged:!!r.corrupt,displayError:!!r.dwm_status,
        key:!!r.key,bytes:r.bytes_au}
    })
    const range=rows.filter(r=>r.rtp90>=168996743&&r.rtp90<=169086742)
    const baseline=phase(rows,...p.normal_s,socket)
    const max=k=>panel[id].length?Math.max(...panel[id].map(x=>x[k])):null
    return {mapped_tcp:0,unmapped_tcp:rows.length,closed_rtp90:[168996743,169086742],
      in_range:range.length,range_gaps:range.reduce((s,r)=>s+r.seqGap,0),
      input_source_missing:rows.reduce((s,r)=>s+r.missing,0),panels:panel[id].length,
      skip_max:max('skip'),evict_max:max('evict'),send_q_max:max('send_q'),
      baseline,limited:phase(rows,...p.weak_s,socket),restored:phase(rows,...p.recovery_s,socket),
      catchup:recovery(rows,...p.recovery_s,baseline.age_ms.p99)}
  }
  const recordings=lines(get('deliveries.log')).map(line=>{
    const {rows,gaps,mp4_frames,packet_hash_ok}=JSON.parse(line)
    return {rows,gaps:gaps.length,mp4_frames,packet_hash_ok}
  })
  return {schema:'edgescope/dual-history/1',anchors:cal.points,normal:client('normal',0),
    weak:client('weak',1),recordings}
}

// A dedicated adapter for an already measured RFC 4571 stream. Only the
// injection coordinates are read from hol.json, never the expected timings.
function hol(get){
  const ip=csv(get('ip.csv')),rx=csv(get('receive.csv')),sync=JSON.parse(get('sync.json'))
  const cal=clocks([sync.before,sync.after])
  let cursor=0
  for(const r of rx){r.lo=cursor;cursor+=r.size+2;r.hi=cursor}
  const cases=JSON.parse(get('hol.json')).map(({target_offset,target_rtp_seq})=>{
    const target=rx.findIndex(r=>r.rtp_seq===target_rtp_seq&&r.lo<=target_offset&&target_offset<r.hi)
    const loss=ip.find(r=>r.dropped&&r.target===target_offset)
    if(target<0||!loss)return null
    let later
    const repair=ip.find(r=>!r.reverse&&!r.dropped&&r.board_ns>loss.board_ns&&
      r.tcp_lo<=loss.tcp_lo&&r.tcp_hi>=loss.tcp_hi)
    if(!repair)return null
    const sack=ip.find(r=>{
      if(!r.reverse||r.ack<0||r.ack>loss.tcp_lo||r.board_ns<=loss.board_ns||r.board_ns>=repair.board_ns)return false
      const edges=r.sack.split('|').map(Number)
      later=rx.find((pkt,i)=>i>target&&pkt.lo>=loss.tcp_hi&&edges.some((a,j)=>
        j%2===0&&a<=pkt.lo&&edges[j+1]>=pkt.hi))
      return !!later
    })
    if(!sack)return {target_rtp_seq,hole:[loss.tcp_lo,loss.tcp_hi],later_rtp_seq:null,sack_to_app_ms:null}
    return {target_rtp_seq,later_rtp_seq:later.rtp_seq,hole:[loss.tcp_lo,loss.tcp_hi],
      later_bytes:[later.lo,later.hi],sack:sack.sack,cumulative_ack:sack.ack,repair_seen_ms:ms((repair.board_ns-loss.board_ns)/1e6),
      sack_to_app_ms:ms(elapsed(later.pc_ns/1e9,cal.project(sack.board_ns/1e9)))}
  })
  return {schema:'edgescope/rfc4571-history/1',anchors:cal.points,cases,
    matched:cases.filter(x=>finite(x?.sack_to_app_ms)).length,unmatched:cases.filter(x=>!finite(x?.sack_to_app_ms)).length}
}
export function timeline(mode,path,read,query){
  const get=f=>read(join(path,f))
  if(mode==='--timeline-history')return legacy(get,readdirSync(path))
  if(mode==='--timeline-hol')return hol(get)
  const events=lines(read(path)).map(x=>JSON.parse(x))
  return query?lookup(events,...query):analyze(events)
}

const nat=x=>Number.isSafeInteger(x)&&x>=0
const duration=(end,start)=>nat(end)&&nat(start)&&end>=start?(end-start)/1e6:null
const single=arr=>arr.length===1?arr[0]:null

function mapUnit(u,s){
  const spans=u.packets
  if(!s||u.complete!==true||u.missing!==0||!Array.isArray(spans)||!spans.length||
    ![s.source,s.pts_ns,s.ring,s.lo,s.hi,s.rtp90,s.first,s.count,u.timestamp,u.first,u.channel,u.ssrc].every(nat)||
    u.timestamp%2**32!==s.rtp90||u.first%65536!==s.first||spans.length!==s.count||
    spans[0][0]!==s.lo||spans.at(-1)[1]!==s.hi||
    (nat(s.channel)&&u.channel!==s.channel)||(nat(s.wire_ssrc)&&u.ssrc!==s.wire_ssrc))return null
  if(s.lengths&&(!Array.isArray(s.lengths)||s.lengths.length!==spans.length))return null
  let end=s.lo
  for(const [i,[lo,hi,seq]] of spans.entries()){
    if(![lo,hi,seq].every(nat)||lo<end||hi<=lo||seq!==i+u.first)return null
    if(s.lengths&&s.lengths[i]!==hi-lo)return null
    end=hi
  }
  return s
}

// One immutable session per file. Connection numbers must not be recycled.
// A missing or ambiguous key invalidates the join, never the receive record.
export function analyze(events){
  const session=single(events.filter(e=>e.kind==='session'))
  requireData(events.every(e=>['send','unit','session','pause','end'].includes(e.kind)),'unknown event')
  requireData(events.filter(e=>e.kind==='session').length<=1,'multiple sessions')
  const identified=!!session?.instance&&nat(session.epoch)
  const byKey=new Map(),seen=new Map(),connections=new Map()
  const key=(id,lo)=>id+'@'+lo
  let sends=0,matched=0,units=0
  for(const e of events){
    if(e.kind==='send'){
      ++sends
      if(identified&&nat(e.connection)&&nat(e.lo)){
        const k=key(e.connection,e.lo)
        byKey.set(k,byKey.has(k)?null:e)
      }
    }else if(e.kind==='unit'){
      ++units
      const id=nat(e.connection)?e.connection:null
      if(!connections.has(id))connections.set(id,[])
      connections.get(id).push(e)
      const k=key(id,e.packets?.[0]?.[0])
      seen.set(k,(seen.get(k)??0)+1)
    }
  }
  requireData(units>0,'no receiving records')
  const clockspec=session?.clock
  const same=clockspec==='monotonic'
  const sync=clocks(Array.isArray(session?.anchors)?session.anchors:[])
  const start=nat(session?.start_ns)?session.start_ns/1e9:null
  function age(stop,source){
    if(!nat(stop)||!nat(source))return null
    return same?duration(stop,source):elapsed(stop/1e9,sync.project(source/1e9))
  }
  const clients=[]
  for(const [connection,list] of connections){
    const frames=[],rows=[]
    let prev=null,prevSend=null,mismatches=0,negativeOrder=0
    const pause=single(events.filter(e=>e.kind==='pause'&&e.connection===connection))
    const display=list.every(u=>nat(u.display_ns))
    const decode=list.every(u=>nat(u.decode_ns))
    const endpoint=display?'display':decode?'decode':'receive'
    for(const u of list){
      const k=key(connection,u.packets?.[0]?.[0])
      const s=seen.get(k)===1?mapUnit(u,byKey.get(k)):null
      if(s)matched++
      if(same&&nat(s?.send_ns)&&nat(u.receive_ns)&&s.send_ns>u.receive_ns)negativeOrder++
      const advertised=s?.advertised??session?.advertised
      if(nat(advertised)&&u.ssrc!==advertised)mismatches++
      const at=u[endpoint+'_ns']
      requireData(nat(at)&&(!prev||at>=prev[endpoint+'_ns']),'unordered receiver clock')
      const missing=s&&prevSend&&s.source>prevSend.source?s.source-prevSend.source-1:null
      const inc=k=>s&&prevSend&&nat(s[k])&&nat(prevSend[k])&&s[k]>=prevSend[k]?s[k]-prevSend[k]:null
      const sendWindow=duration(s?.send_ns,s?.take_ns)
      const row={t:at/1e9-(start??0),endpoint,sendWindow,rtp90:u.timestamp,missing,complete:u.complete,seqGap:u.missing,
        damaged:!u.complete,evict:inc('evict'),skip:inc('skip'),tcp:sendWindow>2000/30?true:null,
        bytes:s?s.hi-s.lo:null,age:age(at,s?.source_ns),decodeAge:age(u.decode_ns,s?.source_ns),
        gap:duration(at,prev?.[endpoint+'_ns']),recvGap:duration(u.receive_ns,prev?.receive_ns),
        decGap:duration(u.decode_ns,prev?.decode_ns),decodeMs:duration(u.decode_ns,u.receive_ns),
        displayMs:duration(u.display_ns,u.decode_ns)}
      rows.push(row)
      frames.push({source:s?.source??null,pts_ns:s?.pts_ns??null,ring:s?.ring??null,
        lo:u.packets?.[0]?.[0]??null,hi:u.packets?.at(-1)?.[1]??null,channel:u.channel,ssrc:u.ssrc,
        advertised:advertised??null,first:u.first,timestamp:u.timestamp,packets:u.packets?.length??0,
        complete:u.complete,hash:u.hash,source_to_ring_ms:ms(duration(s?.enter_ns,s?.source_ns)),
        ring_ms:ms(duration(s?.take_ns,s?.enter_ns)),take_to_send_ms:ms(sendWindow),
        send_to_receive_ms:ms(age(u.receive_ns,s?.send_ns)),decode_ms:ms(row.decodeMs),
        display_sync_ms:ms(row.displayMs),age_ms:ms(row.age)})
      prev=u;prevSend=s
    }
    const n=frames.filter(f=>f.source!==null).length
    const sourceCount=new Set(frames.filter(f=>f.source!==null).map(f=>f.source)).size
    let catchup=null,screen=null
    if(pause&&finite(start)&&nat(pause.begin_ns)&&nat(pause.end_ns)&&pause.end_ns>pause.begin_ns){
      const before=rows.filter(r=>r.t<pause.begin_ns/1e9-start)
      catchup=recovery(rows,pause.end_ns/1e9-start,rows.at(-1).t+1e-6,ranks(before.map(r=>r.age)).p99)
    }
    if(display&&rows.at(-1).t>rows[0].t)screen=phase(rows,rows[0].t,rows.at(-1).t)
    clients.push({connection,endpoint,units:list.length,matched:n,unmatched:list.length-n,
      incomplete:list.filter(u=>!u.complete).length,ssrc_mismatches:mismatches,
      packets:frames.reduce((a,f)=>a+f.packets,0),decoded:list.filter(u=>nat(u.decode_ns)).length,
      unique_source:sourceCount,source_total:session?.frames??null,
      source_missing:nat(session?.frames)&&n===list.length?session.frames-sourceCount:null,
      evict:prevSend?.evict??null,skip:prevSend?.skip??null,
      age_ms:ranks(rows.map(r=>r.age)),gap_ms:ranks(rows.map(r=>r.gap)),catchup,screen,
      receive_before_send_stamp:negativeOrder,
      stages:Object.fromEntries(['source_to_ring_ms','ring_ms','take_to_send_ms','send_to_receive_ms',
        'decode_ms','display_sync_ms'].map(k=>[k,ranks(frames.map(f=>f[k]))])),
      stalls:rows.filter(r=>r.gap>2000/30||r.recvGap>2000/30||r.missing>0||r.damaged||r.tcp).map(r=>stall(r,null)),
      frames})
  }
  return {schema:'edgescope/timeline/1',instance:session?.instance??null,epoch:session?.epoch??null,
    record_aligned:single(events.filter(e=>e.kind==='end'))?.record_aligned??null,
    clock:same?'monotonic':sync.points.length>=2?'interpolated':'unknown',anchors:sync.points,
    matched,unmatched_units:units-matched,unmatched_sends:sends-matched,clients}
}

export function lookup(events,connection,offset){
  requireData(nat(connection)&&nat(offset),'expected connection number and stream byte offset')
  const result=analyze(events)
  const units=events.filter(e=>e.kind==='unit'&&e.connection===connection)
  const client=result.clients.find(c=>c.connection===connection)
  const hits=[]
  for(const [i,u] of units.entries()){
    for(const [lo,hi,sequence] of u.packets??[]){
      if(lo<=offset&&offset<hi)hits.push({lo,hi,sequence,frame:client.frames[i]})
    }
  }
  return {instance:result.instance,epoch:result.epoch,connection,offset,hits:hits.length,match:single(hits)}
}
