import {describe} from '../web/public/stats.mjs'

function check(ok){if(!ok)throw Error('Incomplete or invalid loopback trial')}
const integer=x=>Number.isSafeInteger(x)&&x>=0

export function previewTrial(records,checksums){
  const samples=records.trim().split(/\r?\n/).map(s=>JSON.parse(s)),end=samples.pop()
  check(samples.length===150&&end?.end===true&&
    [end.markers,end.bad_step,end.first_tick,end.last_tick].every(integer))
  const slow=samples[0].slow
  check(slow===-1||integer(slow))
  const send=[],normal=[],push=[],interval=[],lag=[]
  let previous=0n,peak=0,overlap=0,retired=false,outside=0
  for(const [i,s] of samples.entries()){
    check(s?.seq===i&&s.slow===slow&&integer(s.ring)&&s.ring>0&&integer(s.push_ns)&&
      typeof s.start_ns==='string'&&/^\d{1,20}$/.test(s.start_ns))
    const start=BigInt(s.start_ns)
    check(start>previous)
    if(i)interval.push(Number(start-previous)/1e6)
    previous=start
    peak=Math.max(peak,s.ring)
    push.push(s.push_ns/1e6)
    const clients=s.diagnostics?.clients
    if(clients==null)continue
    check(Array.isArray(clients)&&clients.length<=2)
    const live=clients.filter(c=>c.mode==='PLAY'&&integer(c.send_bytes)&&integer(c.fd))
    const stalled=live.find(c=>c.fd===slow)
    const fast=live.find(c=>c.fd!==slow)
    if(stalled){
      send.push(stalled.send_bytes)
      if(stalled.outside)outside++
      if(Number.isFinite(stalled.lag_ms))lag.push(stalled.lag_ms)
      if(fast&&stalled.send_bytes>65536)overlap++
    }
    if(fast){
      normal.push(fast.send_bytes)
      if(overlap&&!clients.some(c=>c.fd===slow))retired=true
    }
  }
  const lines=checksums.trim().split(/\r?\n/)
  check(lines.includes('#tb 0: 1/90000'))
  const decoded=lines.filter(x=>!x.startsWith('#')).map(x=>{
    const f=x.split(',').map(t=>t.trim())
    check(f.length===6&&f[0]==='0'&&/^-?\d+$/.test(f[2])&&f[4]==='384'&&/^[0-9a-f]{32}$/i.test(f[5]))
    return {pts:Number(f[2]),hash:f[5]}
  })
  const init=decoded[1]?.pts-decoded[0]?.pts
  const normalSteps=decoded.slice(2).filter((d,i)=>d.pts-decoded[i+1].pts===3000).length
  const pixels=new Set(decoded.map(d=>d.hash)).size
  const wire=end.markers>=91&&end.bad_step===0&&
    ((end.last_tick-end.first_tick)>>>0)===(end.markers-1)*3000
  const pressure=slow===-1?normal.length>0:overlap>0&&retired
  // Keep FFmpeg startup timing explicit. A repeated first PTS is a separate
  // finding even when every measured RTP marker advances normally.
  const isolated=pressure&&wire&&peak<=2*1024*1024&&decoded.length===91&&
    (init===0||init===3000)&&normalSteps===89&&pixels===1
  return {mode:slow===-1?'alone':'stalled',isolated,wire,markers:end.markers,badSteps:end.bad_step,
    decoded:decoded.length,firstPtsDelta:init,steadySteps:normalSteps,uniquePixels:pixels,
    pressureSamples:overlap,retired,peakRingBytes:peak,outsideSamples:outside,
    stalledBytes:describe(send),normalBytes:describe(normal),lagMs:describe(lag),
    pushMs:describe(push),intervalMs:describe(interval)}
}
