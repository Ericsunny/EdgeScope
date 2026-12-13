import test from 'node:test'
import assert from 'node:assert/strict'
import {readFileSync} from 'node:fs'
import {english} from '../web/public/locale.mjs'
import {fields} from '../web/public/stats.mjs'

test('English labels cover both pages, statistics and validation errors',()=>{
  const han=/\p{Script=Han}/u
  const check=s=>{if(han.test(s))assert(!han.test(english(s.trim())),s)}
  for (const name of ['index.html','analysis.html','app.js','analysis.mjs','stats.mjs']){
    const source=readFileSync('web/public/'+name,'utf8')
    const tokens=name.endsWith('.html')?/>[^<>]*?</g:/'[^'\n]*'/g
    for(const [token] of source.matchAll(tokens))check(token.slice(1,-1))
  }
  for(const text of Object.values(fields))check(text)
  assert.equal(english('camera_service'),'camera_service')
  assert.equal(english('结果年龄'),'Result age')
})
