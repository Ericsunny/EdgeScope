import {T,setupLanguage} from './locale.mjs'
import {framePanel} from './frame-panel.mjs'
import {fields,parse,compare,compareAll,statistics,incidents,replay} from './stats.mjs'
const $=id=>document.getElementById(id)
const put=(id,text)=>$(id).textContent=text
const fmt=n=>Number.isFinite(n)?String(+n.toFixed(4)):'—'
const number=id=>$(id).valueAsNumber
let A,B,report,revision=0
const pinned=new Map()
function current(){
  return {metric:$('metric').value,stat:$('stat').value,direction:$('dir').value,limit:number('limit'),min:number('min')}
}
const identify=r=>r.metric+':'+r.stat
$('pin').onclick=()=>{
  if(!report||!B)return
  const r=current()
  pinned.set(identify(r),r)
  render()
}
function displayRules(){
  $('gates').replaceChildren()
  for(const [id,r] of pinned){
    const row=document.createElement('div'),remove=document.createElement('button')
    row.className='settings'
    remove.textContent=T('移除')
    remove.onclick=()=>{pinned.delete(id);render()}
    row.append(id+' · '+(r.direction==='higher'?'↑':'↓')+' '+r.limit+'% · n ≥ '+r.min,remove)
    $('gates').append(row)
  }
}
const verdict=v=>({pass:T('符合规则'),fail:T('超出回退阈值'),insufficient:T('无法判定')})[v]
const reason=r=>({samples:T('样本不足'),missing:T('缺少指标'),zero:T('零基线'),invalid:T('数值无效')})[r]??''
function fail(message){
  report=null
  $('save').disabled=true
  $('error').hidden=false
  put('error',T(message))
}
async function load(){
  const version=++revision
  $('save').disabled=$('summaryPanel').hidden=$('timePanel').hidden=$('error').hidden=true
  A=B=report=null
  pinned.clear()
  put('match','')
  const read=async id=>{
    const f=$(id).files[0]
    if (!f) return null
    if (f.size>16*1024*1024) throw Error(T('单个文件最大 16 MiB'))
    return parse(await f.text())
  }
  put('an',T('等待基线记录'))
  put('bn',T('对照窗口可选'))
  try {
    const [first,second]=await Promise.all([read('a'),read('b')])
    if(version!==revision)return
    if(!first) throw Error(T('请先选择基线记录 A'))
    const file=$('truth').files[0]
    if(file){
      if(file.size>1024*1024)throw Error(T('标注或交付记录无效'))
      first.replay=replay(JSON.parse(await file.text()),first)
      if(version!==revision)return
    }
    if(second)compare(first,second)
    A=first
    B=second
    const keys=labels()
    if(keys.includes('age_ms')) $('metric').value='age_ms'
    $('rule').hidden=!B
    $('summaryPanel').hidden=false
    $('source').value='A'
    $('source').hidden=!B
    choose()
    changeSource()
  } catch(e) {if(version===revision)fail(e.message)}
}
function labels(){
  for(const [id,data] of [['an',A],['bn',B]]) if(data)
    put(id,data.rows+T(' 条记录 · ')+(data.format==='s22'?T('旧格式无会话标识'):data.sessions!=null?data.sessions+T(' 个会话'):data.threads+T(' 个线程')))
  const keys=Object.keys(A.metrics).filter(k=>!B || B.metrics[k])
  $('metric').replaceChildren(...keys.map(k=>new Option(fields[k]?T(fields[k]):k+' · '+A.units[k],k)))
  return keys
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
  const m=A.replay
  if(m)put('match',T('匹配 / 漏录 / 额外 / 未验证')+' · '+[m.matched,m.missed,m.extra,m.unverified].map(x=>x.length).join(' / '))
  if(A.kind==='phases')put('match',T('偶 / 奇开段源帧')+' · '+A.tracks.map(x=>x.opens.join(', ')||'—').join(' / '))
  if(B){
    displayRules()
    try {
      const r=current(),rules=new Map(pinned)
      rules.set(identify(r),r)
      put('pin',pinned.has(identify(r))?T('更新当前规则'):T('添加当前规则'))
      Object.assign(report,compareAll(A,B,[...rules.values()]))
      if(rules.size===1)Object.assign(report,report.results[0])
      $('pin').disabled=pinned.size>=32&&!pinned.has(identify(r))
      $('decision').dataset.result=report.verdict
      const details=report.results.map(({rule,verdict:v,reason:why})=>{
        const d=report.delta[rule.metric][rule.stat]
        return identify(rule)+' · '+verdict(v)+' '+reason(why)+' · B − A '+fmt(d.change)+
          T('　·　变化率 ')+(d.percent===null?'—':fmt(d.percent)+'%')
      })
      put('decision',[verdict(report.verdict),...details].join('\n'))
    } catch(e){put('decision','');return fail(e.message)}
  }
  $('save').disabled=false
}
function updateIncidents(jump=false){
  const data=$('source').value==='A'?A:B
  $('burst').hidden=data?.kind!=='frames'
  if($('burst').hidden)return
  const limit=number('deadline')
  if(!(limit>0)){put('incidentCount',T('异常阈值或窗口无效'));delete data.incidents;return}
  data.incidents=incidents(data,limit)
  put('incidentCount',T('异常窗口')+' · '+data.incidents.length)
  if(jump && data.incidents.length){
    const p=data.timeline[number('cursor')]
    const next=data.incidents.find(w=>w.epoch>p.epoch||w.epoch===p.epoch&&w.first>p.seq)??data.incidents[0]
    $('cursor').value=data.timeline.findIndex(x=>x.epoch===next.epoch&&x.seq===next.first)
    draw()
  }
}
$('deadline').onchange=()=>updateIncidents()
$('nextBurst').onclick=()=>updateIncidents(true)
function changeSource(){
  updateIncidents()
  const data=$('source').value==='A'?A:B
  $('timePanel').hidden=!data.timeline.length && !(A.timeline.length || B?.timeline.length)
  $('cursor').max=Math.max(0,data.timeline.length-1)
  $('cursor').value=0
  draw()
}
function draw(){
  const data=$('source').value==='A'?A:B
  const i=number('cursor'),p=data.timeline[i],isTrace=data.kind==='switches'
  put('traceTitle',isTrace?T('线程调度区间'):T('同一结果的时间线'))
  put('counter',p?(i+1)+' / '+data.timeline.length:T('无对应时间戳'))
  $('bar').hidden=!p
  if(!p){put('legend','');put('info','');return}
  // Keep original device timestamps below the proportional bar.
  if(data.kind==='events'){
    put('traceTitle',T('业务事件'))
    $('bar').hidden=true
    put('legend',p.source+' / '+p.session+' · #'+p.seq+' · '+p.name+' · '+(p.id??''))
    put('info',p.mono_ns+' ns · '+p.type+' '+(p.value??'')+' '+(p.unit??''))
    return
  }
  if(data.kind==='locks'){
    put('traceTitle',T('锁等待与持有'))
    const total=p.wait_ms+p.hold_ms
    $('part').style.width=(total?100*p.wait_ms/total:0)+'%'
    put('legend','TID '+p.tid+' · Mutex '+p.lock+' · '+T('重叠持有线程')+' '+(p.previousOwner??'—'))
    put('info',T('锁申请至获得 · ms')+' '+fmt(p.wait_ms)+' · '+T('持锁 · ms')+' '+fmt(p.hold_ms))
    return
  }
  if(data.kind==='frames'){
    put('traceTitle',T('逐帧时间线'))
    const x=Math.max(p.process_ms??0,p.buffer_ms??0)
    $('part').style.width=(x?100*p.process_ms/x:0)+'%'
    put('legend','Epoch '+p.epoch+' · #'+p.seq+' · Driver '+p.driver+' · '+T('编码完成间隔 · ms')+' '+fmt(p.interval_ms))
    put('info',T('出队间隔 · ms')+' '+fmt(p.dq_interval_ms)+' · '+T('出队至编码完成 · ms')+' '+fmt(p.process_ms)+
      ' · '+T('持有缓冲 · ms')+' '+fmt(p.buffer_ms)+' · DQ '+p.dqNs+' → '+(p.endNs??'—')+' ns')
    return
  }
  const ratio=isTrace?(p.metric==='running_ms'?1:0):(p.ageMs?p.readyMs/p.ageMs:0)
  $('part').style.width=(100*ratio)+'%'
  if(isTrace){
    put('legend','TID '+p.tid+'　·　'+(ratio?T('在核'):T('离核'))+' '+fmt(p.durationMs)+T(' ms　·　起点 CPU ')+p.cpu)
    put('info',p.beginNs+' → '+p.endNs+T(' ns。区间按起点排序。离核包含等待和阻塞，无法单独归因。'))
  } else {
    put('legend',T('采样 #')+p.seq+T('　·　源帧到就绪 ')+fmt(p.readyMs)+T(' ms　·　就绪到接受 ')+fmt(p.lagMs)+T(' ms　·　总计 ')+fmt(p.ageMs)+' ms')
    put('info',T('目标机单调时间　')+p.sourceNs+' → '+p.readyNs+' → '+p.acceptNs+T(' ns。每个采样点对应最近一次有效结果。'))
  }
}
const refreshFrames=framePanel()
setupLanguage(()=>{
  refreshFrames()
  if(A){
    const selected=$('metric').value
    labels()
    $('metric').value=selected
    render()
    draw()
  }else if ($('a').files.length || $('b').files.length) load()
})
for(const id of ['a','b','truth']) $(id).onchange=load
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
