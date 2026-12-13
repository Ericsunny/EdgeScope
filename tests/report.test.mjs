import assert from 'node:assert/strict'
import test from 'node:test'
import {compare,describe,parse} from '../web/public/stats.mjs'
import {spawnSync} from 'node:child_process'

function samples(values){
  return parse('time_utc,session,seq,mono_ms,cpu_pct\n'+values.map((n,i)=>
    '2026-01-01T00:00:00Z,A,'+(i+1)+','+(i*1000)+','+(n??'')).join('\n'))
}
test('nearest ranks use only finite observations, including zero',()=>{
  assert.deepEqual(describe([null,0,1,3,4]),{n:4,missing:1,mean:2,p50:1,p95:4,p99:4,max:4})
  assert.equal(describe([null]).max,null)
  const x=describe(Array.from({length:100},(_,i)=>100-i))
  assert.deepEqual([x.p50,x.p95,x.p99],[50,95,99])
})
test('comparison direction, exact boundary, missing values and zero baseline',()=>{
  const r={metric:'cpu_pct',stat:'p95',direction:'lower',limit:5,min:1}
  const a=samples([20]),b=samples([21])
  assert.equal(compare(a,b,r).verdict,'pass')
  assert.equal(compare(a,samples([22]),r).verdict,'fail')
  assert.equal(compare(a,samples([18]),{...r,direction:'higher'}).verdict,'fail')
  assert.equal(compare(a,b,{...r,min:2}).verdict,'insufficient')
  for(const base of [0,null]) assert.equal(compare(samples([base]),b,r).verdict,'insufficient')
  assert.throws(()=>compare(a,b,{...r,metric:'unknown'}))
  assert.throws(()=>samples(['NaN']))
})
test('trace pairing is per thread, loss or missing footer is rejected',()=>{
  const example={schema:'edgescope/switch/1',pid:2,tid:2,cpu:0,lost:0,start_ticks:'8'}
  const e=(tid,direction,mono_ns)=>({...example,tid,direction,mono_ns})
  const end={schema:'edgescope/trace-end/1',reason:'timeout',threads:2,events:4,lost:0}
  const ns=10n**17n
  const rows=[e(2,'in',String(ns)),e(3,'out','10'),e(2,'out',String(ns+123n)),e(3,'in','3000010')]
  const run=x=>parse(x.map(v=>JSON.stringify(v)).join('\n'))
  const a=run([...rows,end])
  assert.equal(a.metrics.running_ms.mean,.000123)
  assert.equal(a.metrics.offcpu_ms.mean,3)
  assert.throws(()=>run(rows))
  assert.throws(()=>run([...rows,{...end,lost:1}]))
  assert.throws(()=>run([...rows.slice(0,3),rows[1],end]))
  assert.throws(()=>compare(a,samples([1])))
})
test('CLI report exit codes distinguish a regression, inconclusive evidence and invalid rules',()=>{
  for(const [rule,status] of [['lower:5:3',1],['higher:5:3',0],['lower:5:20',3],['other:5:3',2]]) {
    const p=spawnSync(process.execPath,['tools/report.mjs','examples/a.csv','examples/b.csv',
      '--rule','age_ms:p95:'+rule],{encoding:'utf8'})
    assert.equal(p.status,status,p.stderr)
    if(status!==2)assert.equal(JSON.parse(p.stdout).A.timeline[0].ageMs,30)
  }
})
