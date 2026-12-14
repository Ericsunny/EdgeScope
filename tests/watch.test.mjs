import test from 'node:test'
import assert from 'node:assert/strict'
import {spawnSync} from 'node:child_process'
import {Camera} from '../web/camera.mjs'

test('watch and the gateway agree on a recorded producer window',{skip:process.platform!=='linux'},()=>{
  const rows=[1,2,3,4].map(i=>{
    const sent=String(i*1e9)
    return {schema:'edgescope/1',seq:i,mono_ms:i*1000,linux:{},camera:{
      schema_version:4,instance:'7',owner:11,recorder:12,now_ns:sent,
      frame:{serial:i,phase:2,epoch:i===4?2:1,generation:1,completed:30*i,received:15*i,
        accepted:15*i,stale:0,reject:[0,0],sent_ns:sent,complete_ns:sent,health:1,valid_ns:sent,
        result_age:{source_ns:String(i*1e9-53000000),ready_ns:sent,accept_ns:sent,
          src_to_ready_ns:'53000000',src_to_accept_ns:'53000000',ready_to_accept_ns:'0'}}}}
  })
  const input=rows.map(r=>JSON.stringify(r)).join('\n')+'\n'
  const run=spawnSync('build/edgescope',['watch','--replay'],{input,encoding:'utf8'})
  assert.equal(run.status,0,run.stderr)
  assert.ok(!run.stdout.includes('\x1b'))
  const camera=new Camera()
  const lines=run.stdout.split('\n').filter(l=>l.startsWith('Camera'))
  assert.equal(lines.length,rows.length)
  rows.forEach((r,i)=>{
    const v=camera.read(JSON.stringify(r.camera))
    assert.equal(v.state,'live')
    const fmt=x=>x===null?'-':x.toFixed(2)
    assert.equal(lines[i],'Camera   FPS '+fmt(v.fps)+'   Hz '+fmt(v.hz)+'   Age '+fmt(v.age)+' ms')
  })
})
