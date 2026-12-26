import {T} from './locale.mjs'
import {analyzeFrames,readInput,reportJSON} from './frame-pair.mjs'
import {perfettoTrace} from './frame-trace.mjs'

const el=key=>document.getElementById('pair'+key)
const ms=ns=>ns==null?'—':String(ns/1000000n)+'.'+String(ns%1000000n).padStart(6,'0')
const label=m=>m.epoch+' / '+m.driver_seq
const pageSize=12

export function framePanel() {
  let revision=0, report=null, page=0, current=-1
  function reset() {
    revision++
    report=null
    page=0
    current=-1
    el('View').hidden=true
    el('Rows').replaceChildren()
    el('Status').textContent=''
    el('Status').dataset.error='false'
    el('Run').disabled=false
  }
  function fail(e) {
    el('Status').dataset.error='true'
    el('Status').textContent=T('无法分析')+' · '+e.message
  }
  function render() {
    if (!report) return
    const {stats:s,frames,warnings}=report
    const group=(title,g)=>T(title)+' '+g.count+' ('+T('达到阈值')+' '+g.tail+')'
    el('Status').textContent=[
      [T('源帧数')+' '+s.N,T('采纳数')+' '+s.V,T('可核对的跳过')+' '+s.skipped,
        T('未确认去向')+' '+s.unobserved,T('拒绝包数')+' '+s.rejected].join('  ·  '),
      group('持有期间就绪',s.during_hold)+'  ·  '+group('其余结果',s.outside_hold),
      T('缺源时间的拒绝包（不计入窗口）')+' '+report.unscoped_rejections.length,
      ...Object.entries(s.rejection_reasons).map(([k,n])=>k+' × '+n),
      ...warnings.slice(0,5),warnings.length>5?'… +'+(warnings.length-5):''
    ].join('\n').trim()
    const start=page*pageSize
    el('View').hidden=false
    el('Next').disabled=!frames.some(x=>x.result?.tail)
    el('PrevPage').disabled=!page
    el('NextPage').disabled=start+pageSize>=frames.length
    el('Page').textContent=(page+1)+' / '+Math.ceil(frames.length/pageSize)
    el('Rows').replaceChildren()
    for (const [i,m] of frames.slice(start,start+pageSize).entries()) {
      const row=document.createElement('tr'),r=m.result
      row.dataset.tail=String(!!r?.tail)
      if (start+i===current) row.setAttribute('aria-current','true')
      const status=m.context_only?'仅上下文':({accepted:'已采纳',skipped:'主动跳过',unobserved:'未确认'})[m.status]
      const state=T(status)+(m.buffer_error?' · V4L2 ERROR ('+m.buffer_flags+')':'')
      for (const v of [label(m),m.frame_seq,state,r?r.generation+' / '+r.serial:'—',
        ms(m.hold_ns),ms(r?.source_to_ready_ns),ms(r?.lag_ns),ms(r?.age_ns),
        r?.holders.map(label).join(', ')||'—']) {
        const cell=document.createElement('td')
        cell.textContent=v
        row.append(cell)
      }
      el('Rows').append(row)
    }
  }
  el('').addEventListener('input',reset)
  el('').addEventListener('change',reset)
  el('Run').onclick=async()=>{
    reset()
    const ticket=revision
    el('Run').disabled=true
    el('Status').textContent=T('读取文件中')
    try {
      const read=key=>{
        const file=el(key).files[0]
        return file?readInput(file,key):undefined
      }
      if (!el('Main').files.length || !el('Side').files.length) throw Error(T('请先选择主路和副路文件'))
      const [main,side,meta,observed]=await Promise.all(['Main','Side','Meta','Window'].map(read))
      if (revision!==ticket) return
      report=analyzeFrames(main,side,{meta,observed,
        from:el('From').value.trim()||undefined,to:el('To').value.trim()||undefined,
        tailMs:el('Tail').value,context:el('Radius').value,
        focus:el('Focus').value.trim()||undefined,tailsOnly:el('Only').checked})
      render()
    } catch(e) { if (revision===ticket) fail(e) }
    finally { if (revision===ticket) el('Run').disabled=false }
  }
  el('PrevPage').onclick=()=>{page--;render()}
  el('NextPage').onclick=()=>{page++;render()}
  el('Next').onclick=()=>{
    const a=report.frames
    let i=a.findIndex((m,i)=>i>Math.max(current,page*pageSize-1) && m.result?.tail)
    if (i<0) i=a.findIndex(m=>m.result?.tail)
    current=i
    page=Math.floor(i/pageSize)
    render()
  }
  function download(trace) {
    if (!report) return
    try {
      const a=document.createElement('a')
      const file=trace?new Blob([perfettoTrace(report)],{type:'application/octet-stream'}):
        new Blob([reportJSON(report)],{type:'application/json'})
      a.href=URL.createObjectURL(file)
      a.download='edgescope-frames.'+(trace?'pftrace':'json')
      a.click()
      setTimeout(()=>URL.revokeObjectURL(a.href),3000)
    } catch(e) { fail(e) }
  }
  el('Trace').onclick=()=>download(true)
  el('Report').onclick=()=>download(false)
  return render
}
