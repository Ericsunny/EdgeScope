import {english} from '../web/public/locale.mjs'
import {readFileSync,statSync} from 'node:fs'
import {parse,compare,compareAll,FrameWatch,frameHeader,replay} from '../web/public/stats.mjs'
import {createInterface} from 'node:readline'
import {once} from 'node:events'
import {topology} from './topology.mjs'
import {incident} from './incident.mjs'
import {previewTrial} from './preview.mjs'
import {paired} from './paired.mjs'
import {timeline} from './timeline.mjs'

async function watch(args){
  const detector=new FrameWatch(...args.map(Number))
  if(args.length>3) throw Error('Expected threshold, before and after')
  let header=false,prev=null
  const emit=async window=>{
    if(!process.stdout.write(JSON.stringify({schema:'edgescope/incident/1',...window})+'\n'))
      await once(process.stdout,'drain')
  }
  for await(const line of createInterface({input:process.stdin,crlfDelay:Infinity})){
    if(!header){if(line!==frameHeader)throw Error('Invalid header');header=true;continue}
    if(line.length>512)throw Error('Frame record too long')
    const d=parse([frameHeader,prev,line].filter(s=>s!==null).join('\n'))
    for(const out of detector.push(d.timeline.at(-1)))await emit(out)
    prev=line
  }
  if(!prev)throw Error('Missing frames')
  const tail=detector.flush()
  if(tail)await emit(tail)
}

function file(path) {
  const st=statSync(path)
  if (!st.isFile() || st.size>16*1024*1024) throw Error('Expected a regular file up to 16 MiB')
  return readFileSync(path,'utf8')
}
function read(path){
  return parse(file(path))
}
try {
  const args=process.argv.slice(2)
  if(args[0]==='--timeline'&&args.length===4){
    console.log(JSON.stringify(timeline(args[0],args[1],file,args.slice(2).map(Number)),null,2))
  }else if(['--timeline-history','--timeline-hol','--timeline'].includes(args[0])&&args.length===2){
    console.log(JSON.stringify(timeline(args[0],args[1],file),null,2))
  }else if(args[0]==='--paired'&&args.length===2){
    const r=paired(file(args[1]))
    console.log(JSON.stringify(r,null,2))
    if(r.verdict!=='faster')process.exitCode=r.verdict==='fail'?1:3
  }else if(args[0]==='--preview-trial'&&args.length===3){
    const r=previewTrial(file(args[1]),file(args[2]))
    console.log(JSON.stringify(r,null,2))
    if(!r.isolated)process.exitCode=1
  }else if(args[0]==='--incident'&&args.length===6){
    const r=incident(JSON.parse(file(args[1])),...args.slice(2).map(file))
    console.log(JSON.stringify(r,null,2))
    if(!r.recoveryPixelsEqual||r.original==='empty-artifact')process.exitCode=1
    else process.exitCode=3
  }else if(args[0]==='--topology'&&args.length===2)console.log(JSON.stringify(topology(file(args[1])),null,2))
  else if(args[0]==='--watch')await watch(args.slice(1))
  else if(args[0]==='--replay'&&args.length===3){
    if(statSync(args[1]).size>1024*1024)throw Error('Labels exceed 1 MiB')
    if(!statSync(args[1]).isFile())throw Error('Expected a regular file')
    const result=replay(JSON.parse(readFileSync(args[1],'utf8')),read(args[2]))
    console.log(JSON.stringify(result,null,2))
  }else run(args)
} catch(error) {
  console.error(english(error.message))
  process.exitCode=2
}
function run(args){
  if (!args.length || (args.length>1 && args.length%2) || args.length>66)
    throw Error('node tools/report.mjs A [B [--rule metric:stat:lower|higher:percent:minSamples]...]')
  const A=read(args[0]), B=args.length>1?read(args[1]):null
  const rules=[]
  for(let i=2;i<args.length;i+=2){
    const parts=args[i+1].split(':')
    if (args[i]!=='--rule'||parts.length!==5 || parts.some(x=>!x.trim())) throw Error('Expected five rule fields')
    const [metric,stat,direction,limit,min]=parts
    rules.push({metric,stat,direction,limit:Number(limit),min:Number(min)})
  }
  const result=!B?{}:rules.length>1?compareAll(A,B,rules):compare(A,B,rules[0])
  console.log(JSON.stringify({schema:'edgescope/report/1',A,B,...result},null,2))
  if (result.verdict==='fail') process.exitCode=1
  if (result.verdict==='insufficient') process.exitCode=3
}
