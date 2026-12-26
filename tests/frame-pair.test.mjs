import test from 'node:test'
import assert from 'node:assert/strict'
import {readFileSync,writeFileSync,mkdtempSync,rmSync,existsSync} from 'node:fs'
import {join} from 'node:path'
import {tmpdir} from 'node:os'
import {gzipSync} from 'node:zlib'
import {spawnSync} from 'node:child_process'
import {analyzeFrames,reportJSON,readInput,limit} from '../web/public/frame-pair.mjs'
import {perfettoTrace} from '../web/public/frame-trace.mjs'
import {framePanel} from '../web/public/frame-panel.mjs'
import {createMonitor} from '../web/server.mjs'

const mainPath='examples/frame-pair/main.csv'
const main=readFileSync(mainPath,'utf8'), side=readFileSync(mainPath+'.side.csv','utf8')
const meta=readFileSync(mainPath+'.meta','utf8')
function row(csv,i,fields) {
  const lines=csv.split('\n'), header=lines[0].split(','), cells=lines[i].split(',')
  for(const [key,value] of Object.entries(fields)){
    const j=header.indexOf(key)
    assert.notEqual(j,-1,key)
    cells[j]=String(value)
  }
  lines[i]=cells.join(',')
  return lines.join('\n')
}
function workspace(t) {
  const dir=mkdtempSync(join(tmpdir(),'edgescope-test-'))
  t.after(()=>rmSync(dir,{recursive:true,force:true}))
  return dir
}

test('separate exact ownership from simultaneous hold, account skips and keep rejection slots detached',()=>{
  const x=analyzeFrames(main,side,{meta})
  assert.deepEqual(x.warnings,[])
  assert.deepEqual(x.stats,{N:4,V:2,skipped:1,unobserved:1,rejected:1,rejection_reasons:{age:1},
    during_hold:{count:1,tail:1},outside_hold:{count:1,tail:1}})
  const [a,b,c,d]=x.frames
  assert.equal(a.result.holders[0].driver_seq,102)
  assert.equal(a.driver_seq,100)
  assert.equal(a.hold_ns,15000000n)
  assert.equal(a.result.age_ns,86000000n)
  const r=a.result
  assert.equal(r.hold_ns,2000000n)
  assert.equal(r.source_to_dq_ns+r.scale_ns+r.return_ns+r.qbuf_to_ready_ns+r.lag_ns,r.age_ns)
  assert.equal(b.skip.reported_by_serial,2)
  assert.equal(c.result.holders.length,0)
  assert.equal(d.status,'unobserved')
  assert.equal(x.rejected[0].result,'age')
  assert.equal(JSON.parse(reportJSON(x)).frames[0].stamp_ns,'9007199255000000')
  assert.equal(analyzeFrames(main,side,{tailMs:'12.000001'}).tails.length,0)
  assert.equal(analyzeFrames(main,side,{tailMs:12}).tails.length,2)
})

test('source window is half-open, retains later holder and accepts a late decision',()=>{
  const options={observed:'{"result":{"t0":"9007199255000000","t1":"9007199288000000"}}'}
  const x=analyzeFrames(main,side,options)
  assert.equal(x.stats.N,1)
  assert.equal(x.stats.V,1)
  assert.equal(x.frames.length,2)
  assert.equal(x.frames[1].driver_seq,102)
  assert.equal(x.frames[1].context_only,true)
  assert.equal(x.frames[1].result,undefined)
  assert.equal(x.rejected.length,0)
  assert.equal(analyzeFrames(main,side,{from:'9007199255000001',to:'9007199288000001'}).stats.skipped,1)
  assert.deepEqual(analyzeFrames(main,side,{focus:'1:100',context:0}).frames,x.frames)
  assert.deepEqual(analyzeFrames(main,side,{tailsOnly:true,context:0}).frames.map(f=>f.driver_seq),[100,102])
  assert.throws(()=>analyzeFrames(main,side,{from:100,to:1}),/reversed/)
  assert.throws(()=>analyzeFrames(main,side,{from:1,to:2}),/no main/)
  assert.throws(()=>analyzeFrames(main,side,{...options,from:'1'}),/choose/)
  assert.throws(()=>analyzeFrames(main,side,{tailMs:'0.0000001'}),/tail-ms/)
  assert.throws(()=>analyzeFrames(main,side,{focus:'1:99'}),/no matching/)
})

function moveReady(t) {
  return row(row(side,1,{ready_ns:t}),2,{dq_ns:'9007199341000000',
    scale_done_ns:'9007199342000000',qbuf_ns:'9007199343000000'})
}

test('holds are [DQ,QBUF), independent of generation and robust to concurrent intervals',()=>{
  const at=t=>analyzeFrames(main,moveReady(t)).frames[0].result.holders
  assert.equal(at('9007199326000000').length,1)
  assert.equal(at('9007199341000000').length,0)
  const x=analyzeFrames(row(main,2,{qbuf_done_mono_ns:'9007199330000001'}),side)
  assert.deepEqual(x.frames[0].result.holders.map(m=>m.driver_seq),[101,102])
  assert.equal(x.stats.during_hold.count,1)
  assert.ok(perfettoTrace(x).length)
  const early=row(main,1,{input_dmabuf:0,input_return_mono_ns:0,qbuf_done_mono_ns:'9007199261000000'})
  assert.equal(analyzeFrames(early,side).frames[0].hold_ns,1000000n)
})

test('only the same worker must finish before its next DQ, even across interleaved generations',()=>{
  const clash=row(side,2,{dq_ns:'9007199328999999'})
  assert.throws(()=>analyzeFrames(main,clash),/DQ before previous ready/)
  assert.equal(analyzeFrames(main,row(side,2,{dq_ns:'9007199329000000'})).stats.V,2)
  const changed=row(clash,2,{generation:2,packet_generation:2,serial:1,cpu_ns:1})
  assert.equal(analyzeFrames(main,row(changed,3,{generation:2,result:'generation'})).stats.V,2)
  const stale=row(changed,3,{generation:2,result:'generation',dq_ns:'9007199328000000',stamp_ns:0})
  assert.throws(()=>analyzeFrames(main,stale),/DQ before previous ready/)
})

test('preserve flagged buffers and keep rejections with unknown source time out of source windows',()=>{
  const flagged=row(main,1,{buffer_flags:8256})
  const missing=row(side,3,{stamp_ns:0})
  for (const opts of [{},{from:'9007199255000000',to:'9007199354000000'}]) {
    const x=analyzeFrames(flagged,missing,opts)
    assert.equal(x.frames[0].buffer_error,true)
    assert.equal(x.frames[0].buffer_flags,8256)
    assert.equal(x.stats.rejected,0)
    assert.equal(x.unscoped_rejections[0].result,'age')
    assert.match(x.warnings.join(' '),/V4L2_BUF_FLAG_ERROR.*without source stamp/)
    assert.match(Buffer.from(perfettoTrace(x)).toString(),/V4L2 ERROR/)
  }
  assert.throws(()=>analyzeFrames(main,row(side,1,{stamp_ns:0})),/missing source stamp/)
})

test('no skip attribution across loss, epoch, serial gap, generation or rejected endpoint',()=>{
  for(const fields of [{driver_breaks:1},{serial:3,skipped:0},{generation:2,packet_generation:2,serial:1},
    {result:'unmatched',epoch:0,frame_seq:0}]) {
    const x=analyzeFrames(main,row(side,2,fields).split('\n').slice(0,3).join('\n')+'\n')
    assert.equal(x.stats.skipped,0)
  }
  const e2=row(row(main,3,{epoch:2}),4,{epoch:2})
  assert.equal(analyzeFrames(e2,row(side,2,{epoch:2})).stats.skipped,0)
  const wrap=row(row(row(main,1,{driver_sequence:4294967295}),2,{driver_sequence:0}),3,{driver_sequence:1})
  assert.equal(analyzeFrames(wrap,row(row(side,1,{driver_seq:4294967295}),2,{driver_seq:1})).stats.skipped,1)
})

test('refuse broken identity, corrupt headers, non-monotonic domains and invalid counters',()=>{
  assert.throws(()=>analyzeFrames(main.split('\n')[0]+'\n',side,{meta}),/no source/)
  assert.throws(()=>analyzeFrames(main,row(side,2,{dq_total:4,q_total:4})),/counters/)
  assert.throws(()=>analyzeFrames(main,row(side,2,{stamp_ns:'9007199255000000'})),/out of order accepted/)
  assert.throws(()=>analyzeFrames(main,row(side,2,{send_lost:1})),/counters/)
  for (const fields of [{epoch:2},{frame_seq:1},{driver_seq:101},{stamp_ns:'9007199255000001'}])
    assert.throws(()=>analyzeFrames(main,row(side,1,fields)),/source mismatch/)
  for (const [csv,re] of [[side.replace('serial','id'),/missing/],[row(side,1,{packet_generation:2}),/generation/],
    [row(side,2,{serial:1}),/duplicate/],[row(side,2,{dq_total:5}),/counters/],
    [row(side,1,{stamp_ns:'9e42'}),/integer/],[row(side,1,{ready_ns:1}),/clock/],
    [side.trimEnd(),/truncation/],[side.replace(',latest,',','),/malformed/]])
    assert.throws(()=>analyzeFrames(main,csv),re)
  for (const [csv,re] of [[row(main,1,{completed:0}),/incomplete/],
    [row(main,2,{frame_seq:0}),/duplicate/],[row(main,1,{buffer_flags:0}),/MONOTONIC/],
    [row(main,1,{input_return_mono_ns:1}),/clock/],[main.replace('epoch','id'),/missing/],
    [row(main,1,{dq_mono_ns:'9223372036854775808'}),/range/],
    [main.split('\n')[0]+'\n'+(main.split('\n')[1]+'\n').repeat(4097),/4096/]])
    assert.throws(()=>analyzeFrames(csv,side),re)
  for (const fields of [{stored:3},{truncated:true},{write_error:true},{clock:'realtime'}])
    assert.throws(()=>analyzeFrames(main,side,{meta:JSON.stringify({...JSON.parse(meta),...fields})}),/meta/)
})

test('bound gzip expansion, catch damaged input and parse CRLF/BOM',async()=>{
  const gz=gzipSync(main)
  assert.equal(await readInput(new Blob([gz]),'main'),main)
  await assert.rejects(readInput(new Blob([gz.slice(0,-4)]),'main'),/decode/)
  await assert.rejects(readInput(new Blob([gzipSync(Buffer.alloc(limit+1))]),'main'),/expanded/)
  await assert.rejects(readInput(new Blob([Buffer.alloc(limit+1)]),'main'),/exceeds/)
  assert.equal(analyzeFrames('\ufeff'+main.replaceAll('\n','\r\n'),side).stats.V,2)
})

test('CLI gzip input, JSON strings and exclusive output',t=>{
  const dir=workspace(t), file=join(dir,'example.pftrace'), report=join(dir,'out.json')
  writeFileSync(join(dir,'pair.gz'),gzipSync(side))
  const run=()=>spawnSync(process.execPath,['tools/frames.mjs','--main',mainPath,'--side',join(dir,'pair.gz'),
    '--meta',mainPath+'.meta','--trace',file,'--report',report],{encoding:'utf8'})
  const ok=run()
  assert.equal(ok.status,0,ok.stderr)
  assert.equal(JSON.parse(ok.stdout).stats.V,2)
  assert.equal(JSON.parse(readFileSync(report)).frames[0].result.lag_ns,'12000000')
  const bytes=readFileSync(file)
  assert.deepEqual(bytes,Buffer.from(perfettoTrace(analyzeFrames(main,side,{meta}))))
  assert.equal(run().status,2)
  assert.deepEqual(bytes,readFileSync(file))
})

test('a blocked second output preserves earlier files and cleans only new reservations',t=>{
  const dir=workspace(t), trace=join(dir,'new.pftrace'), report=join(dir,'existing.json')
  writeFileSync(report,'preserve me')
  const run=path=>spawnSync(process.execPath,['tools/frames.mjs','--main',mainPath,'--side',mainPath+'.side.csv',
    '--trace',trace,'--report',path],{encoding:'utf8'})
  for (const path of [report,dir+'/./new.pftrace',dir+'/absent/out.json']) {
    assert.equal(run(path).status,2)
    assert.equal(readFileSync(report,'utf8'),'preserve me')
    assert.equal(existsSync(trace),false)
  }
})

test('offline page serves all modules without a device or listener and clears obsolete analyses',async t=>{
  const server=createMonitor(new Map())
  for (const path of ['analysis.html','frame-pair.mjs','frame-panel.mjs','frame-trace.mjs']) {
    let status
    server.emit('request',{method:'GET',url:'/'+path,headers:{host:'127.0.0.1:18369'}},
      {writeHead:s=>{status=s},setHeader(){},end:data=>assert.ok(data.length>0)})
    assert.equal(status,200)
  }
  const html=readFileSync('web/public/analysis.html','utf8')
  function element() {
    return {dataset:{},value:'',files:[],children:[],setAttribute(){},append(c){this.children.push(c)},
      replaceChildren(){this.children=[]},addEventListener(k,f){this[k]=f}}
  }
  const nodes=Object.fromEntries([...html.matchAll(/id="(pair\w*)"/g)].map(m=>[m[1],element()]))
  const original=globalThis.document
  globalThis.document={getElementById:id=>nodes[id],createElement:element}
  t.after(()=>{if (original) globalThis.document=original; else delete globalThis.document})
  framePanel()
  nodes.pairMain.files=[new Blob([row(main,1,{buffer_flags:8256})])]
  nodes.pairSide.files=[new Blob([gzipSync(side)])]
  nodes.pairTail.value='10'
  nodes.pairRadius.value='2'
  await nodes.pairRun.onclick()
  assert.equal(nodes.pairRows.children.length,4,nodes.pairStatus.textContent)
  assert.equal(nodes.pairRows.children[0].children[8].textContent,'1 / 102')
  assert.match(nodes.pairRows.children[0].children[2].textContent,/V4L2 ERROR/)
  nodes.pairNext.onclick()
  nodes.pair.input()
  assert.equal(nodes.pairView.hidden,true)
  nodes.pairFocus.value='1:999'
  await nodes.pairRun.onclick()
  assert.equal(nodes.pairStatus.dataset.error,'true')
  assert.equal(nodes.pairRows.children.length,0)
})

// Set only to a trusted local trace_processor_shell executable.
test('Perfetto SQL round-trip with >2^53 ns, simultaneous endpoints and overlapping lanes',
  {skip:!process.env.EDGESCOPE_TRACE_PROCESSOR}, t=>{
    const file=join(workspace(t),'test.pftrace')
    const input=row(main,2,{qbuf_done_mono_ns:'9007199330000001'})
    const zero=moveReady('9007199341000000')
    const query=(...args)=>{
      const p=spawnSync(process.env.EDGESCOPE_TRACE_PROCESSOR,['query','--no-agent',...args],{encoding:'utf8'})
      assert.equal(p.status,0,p.stderr)
      return p.stdout
    }
    writeFileSync(file,perfettoTrace(analyzeFrames(input,side)))
    const output=query('-f','tools/frames.sql',file)
    assert.match(output,/9007199255000000,9007199295000000,9007199329000000,86000000,12000000,"1:101,1:102"/)
    assert.match(output,/1,1,1,0/)
    const sql=readFileSync('tools/frames.sql','utf8')
    const twice=file+'.sql'
    writeFileSync(twice,sql+'\n'+sql)
    assert.equal(query('-f',twice,file).match(/"during_main_hold"/g)?.length,2)
    writeFileSync(file,perfettoTrace(analyzeFrames(row(main,1,{buffer_flags:8256}),side)))
    assert.match(query(file,"select extract_arg(arg_set_id,'debug.buffer_flags') from slice where category='edge.main' and extract_arg(arg_set_id,'debug.buffer_error')=1"),/\n8256\s*$/)
    writeFileSync(file,perfettoTrace(analyzeFrames(main,zero)))
    assert.match(query('-f','tools/frames.sql',file),/9007199341000000,86000000,0,"none"/)
    assert.match(query(file,"select count(*) as edges from flow"),/\n8\s*$/)
    assert.match(query(file,"select count(*) from stats where severity='error' and value>0"),/\n0\s*$/)
  })
