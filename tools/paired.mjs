import {compareAll,describe} from '../web/public/stats.mjs'

function check(ok){
  if(!ok)throw Error('Invalid ABBA trial, input identity or output equivalence')
}
const fields='block,position,arm,case,input_sha256,boxes,equal,wall_ns,cpu_ns'
function metrics(rows){
  return {kind:'events',units:{'app.wall':'ms','app.cpu':'ms'},
    types:{'app.wall':'gauge','app.cpu':'gauge'},
    metrics:{'app.wall':describe(rows.map(r=>r.wall)),'app.cpu':describe(rows.map(r=>r.cpu))}}
}
function summary(rows,min){
  const A=metrics(rows.filter(r=>r.arm==='A')),B=metrics(rows.filter(r=>r.arm==='B'))
  const rules=['wall','cpu'].map((key,i)=>({metric:'app.'+key,stat:i?'mean':'p95',direction:'lower',limit:0,min}))
  const {verdict,results}=compareAll(A,B,rules)
  return {A:A.metrics,B:B.metrics,verdict,wallP95ChangePct:results[0].regression,
    cpuMeanChangePct:results[1].regression}
}

// Require complete blocks in chronological order. Grouping by arm alone would
// hide skipped inputs, cherry-picked outputs and unbalanced warm-up effects.
export function paired(text){
  const [header,...lines]=text.trim().split(/\r?\n/)
  check(header===fields&&lines.length>0&&lines.length<=100000)
  const rows=lines.map(line=>{
    const f=line.split(',')
    const [block,pos,arm,id,sha,boxes,equal,wall,cpu]=f
    check(f.length===9&&[block,pos,id,boxes,wall,cpu].every(x=>
      /^(0|[1-9]\d*)$/.test(x)&&Number.isSafeInteger(Number(x)))&&/^[a-f0-9]{64}$/.test(sha)&&
      +block>0&&+pos>0&&+pos<=4&&arm==='ABBA'[pos-1]&&equal==='1'&&+wall>0&&+cpu>0)
    return {block:+block,pos:+pos,arm,id:+id,sha,boxes:+boxes,wall:+wall/1e6,cpu:+cpu/1e6}
  })
  const n=rows.findIndex(r=>r.pos!==1)
  check(n>0&&rows.length%(n*4)===0)
  const cases=rows.slice(0,n)
  check(new Set(cases.map(r=>r.sha)).size===n)
  for(const [i,r] of rows.entries()){
    const ref=cases[i%n]
    check(r.id===i%n&&r.sha===ref.sha&&r.boxes===ref.boxes&&
      r.block===1+Math.floor(i/(4*n))&&r.pos===1+Math.floor(i/n)%4)
  }
  const blocks=[]
  for(let i=0;i<rows.length;i+=4*n)blocks.push(summary(rows.slice(i,i+4*n),1))
  const pooled=summary(rows,30)
  const improved=x=>x.wallP95ChangePct<0&&x.cpuMeanChangePct<0
  const verdict=blocks.length<3||pooled.verdict==='insufficient'?'insufficient':
    pooled.verdict==='fail'?'fail':improved(pooled)&&blocks.every(improved)?'faster':'mixed'
  return {verdict,cases:n,boxesPerPass:cases.reduce((v,r)=>v+r.boxes,0),blocks,pooled}
}
