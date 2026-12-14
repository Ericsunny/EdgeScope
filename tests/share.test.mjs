import test from 'node:test'
import assert from 'node:assert/strict'
import {spawn} from 'node:child_process'
import {once} from 'node:events'
import {setTimeout as wait} from 'node:timers/promises'
import {profiles} from '../web/relay.mjs'

test('share is opt-in and limited to basic profiles',()=>{
  const d={ssh:'board',binary:'/opt/es',id:'a',label:'a',target:{pid:77}}
  const profile=x=>profiles({devices:[{...d,...x}]}).get('a')
  assert.ok(profile({share:true,modules:['io']}).run.at(-1).endsWith(' --share'))
  assert.throws(()=>profile({share:'yes'}))
  assert.throws(()=>profile({share:true,pss:true}))
})

test('separate readers share one producer and release it on EOF',
  {skip:process.platform!=='linux',timeout:12000},async()=>{
    const read=()=>{
      const p=spawn('build/edgescope',['--pipe','--share','--interval-ms','250','--pid',String(process.pid)])
      p.stdout.setEncoding('utf8')
      return p
    }
    const first=read(),second=read()
    try{
      const next=async p=>JSON.parse((await once(p.stdout,'data'))[0].trim().split('\n').at(-1))
      const [a,b]=await Promise.all([next(first),next(second)])
      const pid=a.observer.pid
      assert.equal(b.observer.pid,pid)
      const closed=once(first,'close')
      first.stdin.end()
      await closed
      assert.equal((await next(second)).observer.pid,pid)
      second.stdin.end()
      await once(second,'close')
      await wait(850)
      assert.throws(()=>process.kill(pid,0),{code:'ESRCH'})
    } finally { first.stdin.end();second.stdin.end() }
})
