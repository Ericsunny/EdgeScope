// Minimal Perfetto Trace / TracePacket / TrackEvent protobuf writer.
// No synthetic offsets or CPU/thread metadata. Every event is a recorded boundary.
// Wire field references: https://github.com/google/perfetto/tree/main/protos/perfetto/trace
const encoder=new TextEncoder()
function varint(bytes,value) {
  let n=BigInt(value)
  if (n<0n || n>0xffffffffffffffffn) throw Error('invalid protobuf integer')
  while(n>=128n) { bytes.push(Number(n&127n)|128); n>>=7n }
  bytes.push(Number(n))
}
function uint(bytes,id,value) {
  varint(bytes,id*8)
  varint(bytes,value)
}
function data(bytes,id,value) {
  const payload=typeof value==='string'?encoder.encode(value):value
  varint(bytes,id*8+2)
  varint(bytes,payload.length)
  bytes.push(...payload)
}
function flow(bytes,id,value) {
  varint(bytes,id*8+1)
  for(let n=BigInt(value),i=0;i<8;i++,n>>=8n) bytes.push(Number(n&255n))
}
function annotation(event,key,value) {
  const entry=[]
  data(entry,10,key)
  if (typeof value==='string') data(entry,6,value)
  else uint(entry,4,value)
  data(event,4,entry)
}
function packet(timestamp,field,payload) {
  const p=[],wrapped=[]
  uint(p,10,1) // trusted_packet_sequence_id
  if (timestamp!=null) uint(p,8,timestamp)
  data(p,field,payload)
  data(wrapped,1,p)
  return Uint8Array.from(wrapped)
}
function track(uuid,name) {
  const desc=[]
  uint(desc,1,uuid)
  data(desc,2,name)
  return packet(null,60,desc)
}
function event(uuid,ts,type,item) {
  const e=[]
  uint(e,9,type)
  uint(e,11,uuid)
  if (item) {
    data(e,22,item.category)
    data(e,23,item.name)
    for(const [k,v] of Object.entries(item.args)) annotation(e,k,v)
    for(const id of item.out) flow(e,47,id)
    if (item.incoming) flow(e,48,item.incoming)
  }
  return packet(ts,11,e)
}

function slices(report) {
  const items=[]
  function add(track,category,name,start,end,args,out=[],incoming=0) {
    items.push({track,category,name,start,end,args,out,incoming})
  }
  let id=0
  for (const m of report.frames) {
    const {epoch,driver_seq,frame_seq,stamp_ns,dq_ns,encode_ns,returned_ns,qbuf_ns,result:r}=m
    const key={epoch,driver_seq,frame_seq,stamp_ns,context_only:+!!m.context_only}
    const label=' #'+driver_seq+(m.buffer_error?' [V4L2 ERROR]':'')
    const srcMain=++id, srcWorker=++id, workerDecision=++id
    const status={...key,status:m.status,buffer_flags:m.buffer_flags,buffer_error:+m.buffer_error,...m.skip}
    add('01 Sources','edge.source',m.status+label,stamp_ns,stamp_ns,status,r?[srcMain,srcWorker]:[srcMain])
    add('02 Main hold','edge.main','Main'+label,dq_ns,qbuf_ns,
      {...status,buffer_index:m.buffer_index,dmabuf:m.dmabuf,dq_ns,qbuf_ns,hold_ns:m.hold_ns,
        encode_ns,returned_ns},[],srcMain)
    if (m.dmabuf) {
      add('03 Main steps','edge.main.step','DQ to encoded'+label,dq_ns,encode_ns,key)
      add('03 Main steps','edge.main.step','Return input'+label,encode_ns,returned_ns,key)
      add('03 Main steps','edge.main.step','QBUF'+label,returned_ns,qbuf_ns,key)
    } else {
      add('03 Main steps','edge.main.step','Early QBUF'+label,dq_ns,qbuf_ns,key)
      add('03 Main steps','edge.main.step','QBUF to encoded'+label,qbuf_ns,encode_ns,key)
    }
    if (!r) continue
    const identity={...key,generation:r.generation,packet_generation:r.packet_generation,serial:r.serial}
    add('04 Source to side DQ','edge.wait','Before DQ'+label,stamp_ns,r.dq_ns,identity)
    add('05 Side worker','edge.worker','Worker'+label,r.dq_ns,r.ready_ns,
      {...identity,policy:r.policy,skipped:r.skipped,driver_breaks:r.driver_breaks,send_lost:r.send_lost,
        dq_ns:r.dq_ns,scale_done_ns:r.scale_done_ns,qbuf_ns:r.qbuf_ns,hold_ns:r.hold_ns,ready_ns:r.ready_ns},
      [workerDecision],srcWorker)
    add('06 Side steps','edge.worker.step','Scale'+label,r.dq_ns,r.scale_done_ns,identity)
    add('06 Side steps','edge.worker.step','QBUF'+label,r.scale_done_ns,r.qbuf_ns,identity)
    add('06 Side steps','edge.worker.step','QBUF to ready'+label,r.qbuf_ns,r.ready_ns,identity)
    add('07 Ready to accept','edge.result',(r.tail?'Tail':'Accept')+label,r.ready_ns,r.apply_ns,
      {...identity,age_ns:r.age_ns,lag_ns:r.lag_ns,ready_ns:r.ready_ns,apply_ns:r.apply_ns,
        source_to_ready_ns:r.source_to_ready_ns,source_to_dq_ns:r.source_to_dq_ns,
        threshold_ns:report.tail_ns,tail:+r.tail,hold_count:r.holders.length,
        holders:r.holders.map(h=>h.epoch+':'+h.driver_seq).join(',')||'none'},[],workerDecision)
  }
  for (const r of report.rejected) {
    add('08 Rejected packets','edge.reject',r.result+' #'+r.driver_seq,r.apply_ns,r.apply_ns,
      {reason:r.result,slot_epoch:r.epoch,slot_frame_seq:r.frame_seq,generation:r.generation,
        packet_generation:r.packet_generation,driver_seq:r.driver_seq,serial:r.serial,stamp_ns:r.stamp_ns})
  }
  return items
}

const byStart=(a,b)=>a.start<b.start?-1:a.start>b.start?1:0
export function perfettoTrace(report) {
  // Colour overlapping intervals separately. Stable sort preserves end before
  // next begin on each reused lane and producer before consumer on ties.
  const lanes=new Map(),descriptors=[],events=[]
  for (const s of slices(report).sort(byStart)) {
    if (!lanes.has(s.track)) lanes.set(s.track,[])
    const group=lanes.get(s.track)
    let lane=group.find(l=>l.end<=s.start)
    if (!lane) {
      if (group.length>=64) throw Error('more than 64 overlapping lanes on '+s.track)
      lane={uuid:descriptors.length+1}
      descriptors.push(track(lane.uuid,s.track+(group.length?' / '+(group.length+1):'')))
      group.push(lane)
    }
    lane.end=s.end
    const instant=s.start===s.end
    events.push({start:s.start,uuid:lane.uuid,type:instant?3:1,item:s})
    if (!instant) events.push({start:s.end,uuid:lane.uuid,type:2})
  }
  const chunks=descriptors
  let size=chunks.reduce((n,b)=>n+b.length,0)
  for (const e of events.sort(byStart)) {
    const bytes=event(e.uuid,e.start,e.type,e.item)
    size+=bytes.length
    if (size>64*1024*1024) throw Error('trace exceeds 64 MiB, select a narrower window')
    chunks.push(bytes)
  }
  const output=new Uint8Array(size)
  let offset=0
  for (const b of chunks) {output.set(b,offset);offset+=b.length}
  return output
}
