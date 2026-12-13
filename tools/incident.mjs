import {parse} from '../web/public/stats.mjs'

function requireEvidence(ok,label){
  if(!ok)throw Error('Invalid incident evidence: '+label)
}
function decoded(text){
  const frames=text.trim().split(/\r?\n/).filter(x=>!x.startsWith('#'))
  return frames.map(line=>{
    const parts=line.split(',').map(x=>x.trim())
    requireEvidence(parts.length===6&&parts[0]==='0'&&/^[1-9]\d*$/.test(parts[4])&&
      /^[0-9a-f]{32}$/i.test(parts[5]),'framemd5')
    return parts.slice(4).join('/')
  })
}

// Audit ONE selected recording. Relay observed delivery state without granting
// a success from the existence of files or from a successful recovery.
export function incident(meta,trace,packets,raw,copy){
  const data=parse(trace)
  requireEvidence(data.kind==='phases' && meta?.schema==='edgescope/incident-audit/1','format')
  const rows=trace.trim().split(/\r?\n/).slice(1).map(s=>s.split(',').map(Number))
  const [header,...table]=packets.trim().split(/\r?\n/)
  const a=decoded(raw),b=decoded(copy)
  requireEvidence(header==='frame_seq,packet_index,media_ms,capture_ms,bytes,decodable_start'&&
    rows.length===table.length && rows.length===a.length,'input counts')
  let origin,previous=-1,total=0
  const tracks=data.tracks.map(t=>({...t,hits:0,longest:0,readyLongest:0,rejected:[],sampled:0}))
  const streak=[0,0],ready=[0,0]
  for(const [i,line] of table.entries()){
    const [seq,t,phase,hit,,run,pre,d0,d1]=rows[i]
    const values=line.split(',')
    const [id,index,ms,capture,bytes,key]=values.map(Number)
    if(!i)origin=ms
    requireEvidence(values.length===6&&values.every(x=>/^\d+(?:\.\d+)?$/.test(x))&&
      id===seq&&id===rows[0][0]+i&&index===0&&Number.isSafeInteger(bytes)&&bytes>0&&
      [0,1].includes(key)&&(i||key===1)&&capture===ms&&ms>previous&&
      (!i||ms-previous<100)&&Math.abs(ms-origin-t)<0.1,'packet or clock at '+i)
    previous=ms
    total+=bytes
    const track=tracks[phase],decision=phase?d1:d0
    track.sampled++
    track.hits+=hit
    streak[phase]=hit?streak[phase]+1:0
    ready[phase]=hit&&pre>=0?ready[phase]+1:0
    requireEvidence(run===streak[phase] && [d0,d1].every(d=>d<=6) &&
      (pre===-1||pre>=rows[0][0]&&pre<=seq) &&
      (![1,5].includes(phase?d0:d1)),'phase at '+seq)
    track.longest=Math.max(track.longest,run)
    track.readyLongest=Math.max(track.readyLongest,ready[phase])
    if(decision===5) {
      requireEvidence(pre===-1&&run>=3,'expected warm-up rejection')
      track.rejected.push(seq)
    }
    if(decision===1)requireEvidence(pre>=0&&run>=3,'open without eligibility')
  }
  const {triggerSource,trigger,rawBytes,mp4Bytes,receiptBytes}=meta
  const includes=x=>Number.isSafeInteger(x)&&x>=rows[0][0]&&x<=rows.at(-1)[0]
  requireEvidence(total===rawBytes&&includes(triggerSource)&&includes(trigger)&&triggerSource<=trigger&&
    [mp4Bytes,receiptBytes].every(x=>Number.isSafeInteger(x)&&x>=0),'metadata')
  return {frames:a.length,first:rows[0][0],last:rows.at(-1)[0],triggerSource,trigger,tracks,
    original:!mp4Bytes||!receiptBytes?'empty-artifact':'needs-verification',
    recoveryFrames:b.length,recoveryPixelsEqual:a.length===b.length&&a.every((v,i)=>v===b[i])}
}
