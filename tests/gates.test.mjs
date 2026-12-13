import test from 'node:test'
import assert from 'node:assert/strict'
import {spawnSync} from 'node:child_process'
import {readFileSync} from 'node:fs'
import {compareAll,parse} from '../web/public/stats.mjs'
const [a,b]=['a','b'].map(s=>parse(readFileSync('examples/'+s+'.csv','utf8')))
const fps={metric:'main_fps',stat:'mean',direction:'higher',limit:0,min:3}
const age={metric:'age_ms',stat:'p95',direction:'lower',limit:12.5,min:3}
const missing={...fps,metric:'rga_pct'}
test('all metrics must pass, failure dominates insufficient data, no implicit zero',()=>{
  const run=(...rules)=>compareAll(a,b,rules)
  assert.equal(run(fps,age).verdict,'pass')
  assert.equal(run(fps,missing).verdict,'insufficient')
  const result=run(fps,{...age,limit:12},missing,{...fps,metric:'queue_bytes'},{...age,stat:'mean',min:4})
  assert.equal(result.verdict,'fail')
  assert.deepEqual(result.results.map(r=>r.reason),[null,null,'missing','zero','samples'])
  for(const list of [[],[fps,fps],[{...fps,metric:'unknown'}],Array(33).fill(age)])
    assert.throws(()=>run(...list))
})
test('multiple CLI rules preserve report and exit contracts',()=>{
  for(const [rule,status] of [['age_ms:p95:lower:12.5:3',0],['age_ms:p95:lower:5:3',1],
      ['main_fps:mean:higher:5:3',2],['rga_pct:mean:lower:5:3',3]]){
    const p=spawnSync(process.execPath,['tools/report.mjs','examples/a.csv','examples/b.csv',
      '--rule','main_fps:mean:higher:0:3','--rule',rule],{encoding:'utf8'})
    assert.equal(p.status,status,p.stderr)
    if(status!==2)assert.equal(JSON.parse(p.stdout).results.length,2)
  }
})
