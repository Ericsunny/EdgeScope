import test from 'node:test'
import assert from 'node:assert/strict'
import {spawn,spawnSync} from 'node:child_process'
import {once} from 'node:events'

test('trace requires an explicit target and bounded duration',{skip:process.platform!=='linux'},()=>{
  for (const args of [[],['--pid','0','--trace-ms','100'],['--pid','1','--trace-ms','60001']]) {
    const result=spawnSync('build/edgescope-trace',args)
    assert.equal(result.status,2)
    assert.equal(result.stdout.length,0)
  }
})

test('only the fixture is traced, or perf access is explicitly refused',
  {skip:process.platform!=='linux',timeout:8000},async t=>{
    const target=spawn('build/activity')
    const exit=once(target,'exit')
    try {
      const [data]=await once(target.stdout,'data')
      assert.equal(Number(data),target.pid)
      const r=spawnSync('build/edgescope-trace',['--pid',String(target.pid),'--trace-ms','400'],
        {encoding:'utf8',timeout:3000})
      if (r.status===2 && /perf_event_open.*(Permission denied|Operation not permitted)/.test(r.stderr)) {
        assert.equal(r.stdout,'')
        t.diagnostic('Access refused. Live switches must be checked on a perf-enabled machine.')
        return
      }
      assert.equal(r.status,0,r.stderr)
      const rows=r.stdout.trim().split('\n').map(JSON.parse)
      const end=rows.pop()
      assert.deepEqual(end,{schema:'edgescope/trace-end/1',reason:'timeout',threads:2,events:rows.length,lost:0})
      assert.equal(new Set(rows.map(x=>x.tid)).size,2)
      assert(rows.every(x=>x.pid===target.pid && ['in','out'].includes(x.direction)))
    } finally {
      if (target.exitCode===null) target.kill('SIGTERM')
      await exit
    }
})

test('PMU uses a private target and either counts or fails without zero samples',
  {skip:process.platform!=='linux'},()=>{
    const r=spawnSync('build/edgescope-trace',['--tid',String(process.pid),'--pmu-ms','100'],{encoding:'utf8'})
    if(r.status===2){
      assert.match(r.stderr,/PMU/)
      assert.equal(r.stdout,'')
    }else{
      assert.equal(r.status,0)
      assert.equal(JSON.parse(r.stdout).tid,process.pid)
    }
  })
