import {english} from '../web/public/locale.mjs'
import {readFileSync,statSync} from 'node:fs'
import {parse,compare} from '../web/public/stats.mjs'

function read(path) {
  const st=statSync(path)
  if (!st.isFile() || st.size>16*1024*1024) throw Error('Expected a regular file up to 16 MiB')
  return parse(readFileSync(path,'utf8'))
}
try {
  const args=process.argv.slice(2)
  if (![1,2,4].includes(args.length) || (args.length===4 && args[2]!=='--rule'))
    throw Error('node tools/report.mjs A [B [--rule metric:stat:lower|higher:percent:minSamples]]')
  const A=read(args[0]), B=args[1]?read(args[1]):null
  let rule=null
  if (args.length===4){
    const parts=args[3].split(':')
    if (parts.length!==5 || parts.some(x=>!x.trim())) throw Error('Expected five rule fields')
    const [metric,stat,direction,limit,min]=parts
    rule={metric,stat,direction,limit:Number(limit),min:Number(min)}
  }
  const result=B?compare(A,B,rule):{}
  console.log(JSON.stringify({schema:'edgescope/report/1',A,B,...result},null,2))
  if (result.verdict==='fail') process.exitCode=1
  if (result.verdict==='insufficient') process.exitCode=3
} catch(error) {
  console.error(english(error.message))
  process.exitCode=2
}
