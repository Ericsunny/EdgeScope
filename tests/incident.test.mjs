import test from 'node:test'
import assert from 'node:assert/strict'
import {incident} from '../tools/incident.mjs'
const meta={schema:'edgescope/incident-audit/1',triggerSource:14,trigger:14,rawBytes:50,mp4Bytes:0,receiptBytes:0}
const trace=['seq,offset_ms,phase,hit,score,streak,pre_seq,decision0,decision1',
  '10,0,0,1,1,1,10,0,0','11,30,1,0,0,0,10,0,0','12,60,0,1,1,2,10,0,0',
  '13,90,1,0,0,0,10,0,0','14,120,0,1,1,3,10,1,0'].join('\n')
const packets=['frame_seq,packet_index,media_ms,capture_ms,bytes,decodable_start',
  ...Array.from({length:5},(_,i)=>[10+i,0,1+30*i,1+30*i,10,+!i].join(','))].join('\n')
const raw=Array.from({length:5},(_,i)=>'0, '+i+', '+i+', 1, 640, '+String(i).repeat(32)).join('\n')
test('reconstructed pixels never certify an original recording',()=>{
  const r=incident(meta,trace,packets,raw,raw)
  assert.equal(r.recoveryPixelsEqual,true)
  assert.equal(r.original,'empty-artifact')
  assert.deepEqual(r.tracks[0].opens,[14])
  assert.equal(incident({...meta,mp4Bytes:21,receiptBytes:3},trace,packets,raw,raw).original,'needs-verification')
  assert.equal(incident(meta,trace,packets,raw,raw.slice(0,-1)+'a').recoveryPixelsEqual,false)
})
test('reject mismatched time, trigger, run, packet sizes or decoder counts',()=>{
  for(const [m,t,p,r] of [[{...meta,trigger:16},trace,packets,raw],[meta,trace.replace('14,120','14,150'),packets,raw],
    [meta,trace.replace('1,3,10','1,2,10'),packets,raw],[{...meta,rawBytes:49},trace,packets,raw],
    [meta,trace,packets,raw.split('\n').slice(1).join('\n')]])
    assert.throws(()=>incident(m,t,p,r,raw))
})
