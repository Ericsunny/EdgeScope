import {fields,parse,compare,statistics} from './stats.mjs'
const $=id=>document.getElementById(id)
const put=(id,text)=>$(id).textContent=text
const fmt=n=>Number.isFinite(n)?String(+n.toFixed(4)):'—'
const number=id=>$(id).valueAsNumber
let A,B,report,revision=0
function fail(message){
  report=null
  $('save').disabled=true
  $('error').hidden=false
  put('error',message)
}
async function load(){
  const version=++revision
  $('save').disabled=$('summaryPanel').hidden=$('timePanel').hidden=$('error').hidden=true
  A=B=report=null
  const read=async id=>{
    const f=$(id).files[0]
    if (!f) return null
    if (f.size>16*1024*1024) throw Error('单个文件最大 16 MiB')
    return parse(await f.text())
  }
  put('an','等待基线记录')
  put('bn','对照窗口可选')
  try {
    const [first,second]=await Promise.all([read('a'),read('b')])
    if(version!==revision)return
    if(!first) throw Error('请先选择基线记录 A')
    if(second)compare(first,second)
    A=first
    B=second
    for(const [id,data] of [['an',A],['bn',B]]) if(data)
      put(id,data.rows+' 条记录 · '+(data.kind==='samples'?data.sessions+' 个会话':data.threads+' 个线程'))
    const keys=Object.keys(A.metrics).filter(k=>!B || B.metrics[k])
    $('metric').replaceChildren(...keys.map(k=>new Option(fields[k],k)))
    if(keys.includes('age_ms')) $('metric').value='age_ms'
    $('rule').hidden=!B
    $('summaryPanel').hidden=false
    $('source').value='A'
    $('source').hidden=!B
    choose()
    changeSource()
  } catch(e) {if(version===revision)fail(e.message)}
}
function choose(){
  $('dir').value=['main_fps','accepted_hz'].includes($('metric').value)?'higher':'lower'
  render()
}
function render(){
  if(!A)return
  const metric=$('metric').value
  $('summaryRows').replaceChildren()
  for (const [name,d] of [['A',A],['B',B]]) {
    if(!d)continue
    const row=$('summaryRows').insertRow(),x=d.metrics[metric]
    for(const v of [name,x.n+' / '+x.missing,...statistics.map(s=>fmt(x[s]))]) row.insertCell().textContent=v
  }
  $('error').hidden=true
  report={schema:'edgescope/report/1',A,B}
  if(B){
    const stat=$('stat').value
    try {
      Object.assign(report,compare(A,B,{metric,stat,direction:$('dir').value,limit:number('limit'),min:number('min')}))
      const d=report.delta[metric][stat],v=report.verdict
      $('decision').dataset.result=v
      put('decision',({pass:'符合规则',fail:'超出回退阈值',insufficient:'无法判定'})[v]+
        '　·　B − A  '+fmt(d.change)+'　·　变化率 '+(d.percent===null?'—':fmt(d.percent)+'%'))
    } catch(e){put('decision','');return fail(e.message)}
  }
  $('save').disabled=false
}
function changeSource(){
  const data=$('source').value==='A'?A:B
  $('timePanel').hidden=!data.timeline.length && !(A.timeline.length || B?.timeline.length)
  $('cursor').max=Math.max(0,data.timeline.length-1)
  $('cursor').value=0
  draw()
}
function draw(){
  const data=$('source').value==='A'?A:B
  const i=number('cursor'),p=data.timeline[i],isTrace=data.kind==='switches'
  put('traceTitle',isTrace?'线程调度区间':'同一结果的时间线')
  put('counter',p?(i+1)+' / '+data.timeline.length:'无对应时间戳')
  $('bar').hidden=!p
  if(!p){put('legend','');put('info','');return}
  // Keep original device timestamps below the proportional bar.
  const ratio=isTrace?(p.metric==='running_ms'?1:0):(p.ageMs?p.readyMs/p.ageMs:0)
  $('part').style.width=(100*ratio)+'%'
  if(isTrace){
    put('legend','TID '+p.tid+'　·　'+(ratio?'在核':'离核')+' '+fmt(p.durationMs)+' ms　·　起点 CPU '+p.cpu)
    put('info',p.beginNs+' → '+p.endNs+' ns。区间按起点排序。离核包含等待和阻塞，无法单独归因。')
  } else {
    put('legend','采样 #'+p.seq+'　·　源帧到就绪 '+fmt(p.readyMs)+' ms　·　就绪到接受 '+fmt(p.lagMs)+' ms　·　总计 '+fmt(p.ageMs)+' ms')
    put('info','目标机单调时间　'+p.sourceNs+' → '+p.readyNs+' → '+p.acceptNs+' ns。每个采样点对应最近一次有效结果。')
  }
}
for(const id of ['a','b']) $(id).onchange=load
$('clear').onclick=()=>{$('b').value='';load()}
$('metric').onchange=choose
for (const id of ['stat','dir','limit','min']) $(id).oninput=render
$('source').onchange=changeSource
$('cursor').oninput=draw
$('save').onclick=()=>{
  if(!report)return
  const link=document.createElement('a')
  link.href=URL.createObjectURL(new Blob([JSON.stringify(report,null,2)],{type:'application/json'}))
  link.download='edgescope-report.json'
  link.click()
  setTimeout(()=>URL.revokeObjectURL(link.href),3000)
}
