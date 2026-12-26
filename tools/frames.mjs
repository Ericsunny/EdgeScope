#!/usr/bin/env node
import { openAsBlob } from 'node:fs'
import { open, lstat, unlink } from 'node:fs/promises'
import { parseArgs } from 'node:util'
import { analyzeFrames, readInput, reportJSON } from '../web/public/frame-pair.mjs'
import { perfettoTrace } from '../web/public/frame-trace.mjs'

const usage=`node tools/frames.mjs --main main.csv --side main.csv.side.csv [options]
  --meta main.csv.meta           validate completeness of main capture
  --observed observed.json       use result.t0, result.t1 (source ns)
  --from-ns NS --to-ns NS        alternative half-open source window
  --tail-ms MS                   ready to accept >= MS (default 10)
  --focus EPOCH:DRIVER           select a source plus neighbours
  --tails-only                   select all tails plus neighbours instead
  --context N                    radius in main rows, 0..64 (default 2)
  --report PATH                  write detailed JSON (ns as decimal strings)
  --trace PATH                   write native Perfetto .pftrace
Input files may be gzip. Counts on stdout cover the source window before
focus filtering. Existing output files are never overwritten.`

// Reserve every output exclusively before writing any bytes. A second path
// can alias the first even if the argument strings differ.
async function saveAll(outputs) {
  const created=[]
  try {
    for (const [path,data] of outputs) {
      const file=await open(path,'wx',0o600)
      const item={path,file,data}
      created.push(item)
      item.id=await file.stat({bigint:true})
    }
    for (const {file,data} of created) await file.writeFile(data)
    for (const {file} of created) await file.close()
  } catch (error) {
    for (const {path,file,id} of created) {
      await file.close().catch(()=>{})
      try {
        const current=await lstat(path,{bigint:true})
        if (id && id.ino && current.ino===id.ino && current.dev===id.dev) await unlink(path)
      } catch (cleanup) {
        if (cleanup.code!=='ENOENT') console.error('frames: cleanup failed: '+cleanup.message)
      }
    }
    throw error
  }
}

async function main() {
  const strings=['main','side','meta','observed','from-ns','to-ns','tail-ms','focus','context','trace','report']
  const bools=['help','tails-only']
  const {values,tokens}=parseArgs({tokens:true,options:{
    ...Object.fromEntries(strings.map(k=>[k,{type:'string'}])),
    ...Object.fromEntries(bools.map(k=>[k,{type:'boolean'}]))
  }})
  if (values.help) return console.log(usage)
  if (!values.main || !values.side) throw Error(usage)
  if (tokens.length!==new Set(tokens.map(t=>t.name)).size ||
      strings.some(k=>values[k]==='')) throw Error('duplicate or empty option')
  if (values.report && values.report===values.trace) throw Error('choose separate output paths')
  const read=async key=>values[key]?readInput(await openAsBlob(values[key]),key):undefined
  const report=analyzeFrames(await read('main'),await read('side'),{
    meta:await read('meta'),observed:await read('observed'),
    from:values['from-ns'],to:values['to-ns'],tailMs:values['tail-ms'],
    focus:values.focus,context:values.context,tailsOnly:values['tails-only']
  })
  const {frames,rejected,tails,unscoped_rejections,...summary}=report
  const outputs=[]
  if (values.trace) outputs.push([values.trace,perfettoTrace(report)])
  if (values.report) outputs.push([values.report,reportJSON(report)+'\n'])
  await saveAll(outputs)
  console.log(reportJSON({...summary,tail_count:tails.length,exported_main:frames.length,
    unscoped_rejection_count:unscoped_rejections.length,
    exported_results:frames.filter(m=>m.result).length,exported_rejections:rejected.length}))
}
main().catch(e=>{console.error('frames: '+e.message);process.exitCode=2})
