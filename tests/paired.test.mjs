import test from 'node:test'
import assert from 'node:assert/strict'
import {readFileSync} from 'node:fs'
import {spawnSync} from 'node:child_process'
import {paired} from '../tools/paired.mjs'

const csv=readFileSync('docs/decode-paired.csv','utf8')
const lines=csv.trim().split(/\r?\n/)
test('published fixed corpus passes for every ABBA block on both metrics',()=>{
  const r=paired(csv)
  assert.equal(r.verdict,'faster')
  assert.equal(r.boxesPerPass,805)
  assert.equal(r.pooled.A['app.wall'].n,72)
  assert.equal(r.pooled.B['app.wall'].p95,0.825294)
  assert.equal(r.blocks.length,3)
  assert.equal(spawnSync(process.execPath,['tools/report.mjs','--paired','docs/decode-paired.csv']).status,0)
})
test('a missing block, changed digest, different box count or unmatched result cannot pass',()=>{
  assert.equal(paired(lines.slice(0,97).join('\n')).verdict,'insufficient')
  const row=lines[13]
  for(const [field,value] of [[0,'3'],[1,'3'],[2,'A'],[3,'9'],[4,'0'.repeat(64)],[5,'23'],[6,'0'],[7,'0'],[8,'-1']]){
    const edit=row.split(',')
    edit[field]=value
    assert.throws(()=>paired(csv.replace(row,edit.join(','))))
  }
  assert.throws(()=>paired(lines.slice(0,-1).join('\n')))
})
test('no pooled speedup claim with CPU regression or inconsistent blocks',()=>{
  const adjusted=(all)=>lines.map(line=>{
    const f=line.split(',')
    if(f[2]==='B'&&(all||f[0]==='2'))f[8]=all?'3000000':'950000'
    return f.join(',')
  }).join('\n')
  assert.equal(paired(adjusted(true)).verdict,'fail')
  assert.equal(paired(adjusted(false)).verdict,'mixed')
})
