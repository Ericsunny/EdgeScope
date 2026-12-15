import {lang,T,setupLanguage} from './locale.mjs'
const $ = id => document.getElementById(id)
const icons = {
  grid:'M3 3h7v7H3zM14 3h7v7h-7zM3 14h7v7H3zM14 14h7v7h-7z',
  list:'M8 5h13M8 12h13M8 19h13M3 5h.1M3 12h.1M3 19h.1',
  chip:'M5 5h14v14H5zM9 9h6v6H9zM9 2v3m6-3v3M9 19v3m6-3v3M2 9h3m-3 6h3m14-6h3m-3 6h3',
  shield:'M12 2 3 6v6q0 6 9 10 9-4 9-10V6zM8 12l3 3 5-6',
  device:'M3 4h18v13H3zM8 21h8m-4-4v4',
  down:'m6 9 6 6 6-6',arrow:'M4 12h16m-6-6 6 6-6 6',
  pause:'M8 5v14M16 5v14',play:'m6 4 13 8-13 8z',save:'M12 3v12m-5-5 5 5 5-5M4 16v5h16v-5',
  memory:'M3 5h18v12H3zM7 9v4m5-4v4m5-4v4M6 17v3m4-3v3m4-3v3m4-3v3',
  npu:'m12 2 9 5v10l-9 5-9-5V7zM3 7l9 5 9-5m-9 5v10m-5-17 9 5',
  temp:'M9 14V5a3 3 0 1 1 6 0v9a5 5 0 1 1-6 0Zm3-5v8',
  rx:'M4 20 20 4M4 9v11h11',tx:'M4 20 20 4M9 4h11v11'
}
const icon = k=>'<svg aria-hidden="true" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-linecap="round" stroke-linejoin="round" stroke-width="1.8"><path d="'+icons[k]+'"/></svg>'
document.querySelectorAll('[data-icon]').forEach(i=>i.outerHTML=icon(i.dataset.icon))
const finite=Number.isFinite
const integer=n=>format(n,0)
const format=(x,n=1,unit='')=>finite(x) ? x.toFixed(n)+unit : '—'
const pct=v=>format(v,1,'%')
const mhz=v=>format(v,0,' MHz')
const mib=v=>format(finite(v)?v/1024:null,1,' MiB')
const gib=v=>format(finite(v)?v/1048576:null,2,' GiB')
const speed=v=>!finite(v)?'—':v>=1048576?format(v/1048576,2,' MiB/s'):format(v/1024,1,' KiB/s')
const clock=t=>new Date(t).toLocaleTimeString(lang==='en'?'en-GB':'zh-CN',{hour12:false})
const put=(id,value)=>{
  const el=$(id)
  if (el.textContent!==String(value)) el.textContent=value
}
function element(tag,value,cls) {
  const el=document.createElement(tag)
  if (value!==undefined) el.textContent=value
  if (cls) el.className=cls
  return el
}

const metrics={
  fps:['主路处理','fps','device','#147ca8'],
  hz:['检测接受','Hz','grid','#3464ac'],
  age:['结果年龄','ms','npu','#9760c7'],
  queue:['写入队列','KiB','list','#c3711a'],
  cpu:['CPU 负载','%','chip','#0c9284'],
  ram:['内存使用','%','memory','#376be0'],
  npu:['NPU 负载','%','npu','#8056d7'],
  temp:['最高温度','°C','temp','#d67822'],
  rx:['网络接收','KiB/s','rx','#8056d7'],
  tx:['网络发送','KiB/s','tx','#c56b23']
}
let rows=[], sample=null, state='connecting', frozen=null, selected='cpu', span=60
let hover=null, processKey='', keys=[], events, received=0
const view=()=>frozen || {rows,sample:state==='live'?sample:null}
const page=()=>['tasks','hardware'].includes(location.hash.slice(1))?location.hash.slice(1):'overview'
const sessionKey=p=>p.pid+'-'+p.start_ticks

function setupCards(list) {
  if (list.join()===keys.join()) return
  keys=list
  if (!keys.includes(selected)) selected='cpu'
  $('cards').replaceChildren(...keys.map(k=>{
    const [title,,symbol,color]=metrics[k]
    const button=element('button',undefined,'card')
    button.dataset.key=k
    button.style.setProperty('--tone',color)
    button.innerHTML='<span class="label"><span class="badge">'+icon(symbol)+'</span>'+T(title)+'</span>'+
      '<span class="value"><span id="value-'+k+'"></span><small id="unit-'+k+'"></small></span>'+
      '<canvas class="spark" id="spark-'+k+'" aria-hidden="true"></canvas><span class="detail" id="detail-'+k+'"></span>'
    button.onclick=()=>{selected=k;hover=null;render()}
    return button
  }))
}
function canvas(id) {
  const el=$(id), w=el.clientWidth, h=el.clientHeight, ratio=window.devicePixelRatio||1
  if(!w||!h) return null
  if (el.width!==Math.round(w*ratio) || el.height!==Math.round(h*ratio)) {
    el.width=Math.round(w*ratio)
    el.height=Math.round(h*ratio)
  }
  const c=el.getContext('2d')
  c.setTransform(ratio,0,0,ratio,0,0)
  c.clearRect(0,0,w,h)
  return {w,h,c}
}
function windowRows() {
  const all=view().rows, last=all.at(-1)
  return all.filter(x=>last.at-x.at<=span*1000)
}
function chart(metric,small) {
  const box=canvas(small?'spark-'+metric:'graph')
  if(!box) return
  const {w,h,c}=box
  const data=small?view().rows.slice(-35):windowRows()
  const last=data.at(-1)?.at??0
  const duration=Math.max(small?5000:10000,last-(data[0]?.at??last))
  const values=data.map(p=>p[metric]).filter(finite)
  const [,unit,,color]=metrics[metric]
  const high=Math.max(...values,0)
  const low=values.length?Math.min(...values):0
  const range=Math.max(5,high-low)
  const top=small?3:11, bottom=h-(small?3:26), left=small?3:39,right=w-(small?3:27)
  const max=small ? (high+low+range)/2 : unit==='%'?100:Math.max(4,4*Math.ceil(high*1.1/4))
  const min=small?max-range:0
  const x=t=>right-(last-t)*(right-left)/duration
  const y=v=>bottom-(bottom-top)*(v-min)/(max-min)
  if(!small) {
    put('plotTitle',T(metrics[metric][0])+T('趋势 · ')+unit)
    $('blank').hidden=!!values.length
    c.fillStyle='#718397'
    c.font='11px system-ui'
    c.textBaseline='middle'
    c.textAlign='right'
    for (let i=0;i<5;i++) {
      const n=max*i/4
      c.fillText(String(n),left-9,y(n))
      c.fillStyle='#e8eef3'
      c.fillRect(left,y(n),right-left,1)
      c.fillStyle='#718397'
    }
    c.textAlign='center'
    const steps=w<380?2:w<560?4:6
    if(last) for(let i=0;i<=steps;i++) {
      const t=last-duration*(1-i/steps)
      c.fillText(clock(t),x(t),h-8)
    }
    const sorted=[...values].sort((a,b)=>a-b)
    const mean=values.reduce((sum,v)=>sum+v,0)/values.length
    put('summary',values.length?T('均值 ')+format(mean,2)+T('　·　采样 P95 ')+format(sorted[Math.ceil(.95*sorted.length)-1],2)+
      T('　·　最大 ')+format(high,2)+'　·　'+values.length+T(' 个有效点'):T('暂无趋势数据'))
  }
  const gradient=c.createLinearGradient(0,0,0,bottom)
  gradient.addColorStop(0,color+'40')
  gradient.addColorStop(1,color+'03')
  let segment=[]
  function flush(){
    if(!segment.length) return
    const first=segment[0],end=segment.at(-1)
    c.beginPath()
    c.moveTo(...first)
    for(const p of segment.slice(1)) c.lineTo(...p)
    c.strokeStyle=color
    c.lineWidth=small?1.6:2
    c.lineJoin='round'
    c.stroke()
    c.lineTo(end[0],bottom)
    c.lineTo(first[0],bottom)
    c.closePath()
    c.fillStyle=gradient
    c.fill()
    c.beginPath()
    c.arc(...end,small?1.9:3.2,0,2*Math.PI)
    c.fillStyle=color
    c.fill()
    segment=[]
  }
  let prev
  for(const p of data){
    if (!finite(p[metric]) || prev?.session!==p.session || p.at-prev.at>3000 ||
      (['fps','hz','age','queue'].includes(metric) && p.camera?.key!==prev?.camera?.key)) flush()
    if (finite(p[metric])) segment.push([x(p.at),y(p[metric])])
    prev=p
  }
  flush()
  if(small) return
  const tip=$('tip')
  tip.hidden=true
  if (hover!==null && data.length) {
    const p=data.reduce((a,b)=>Math.abs(x(a.at)-hover)<Math.abs(x(b.at)-hover)?a:b)
    c.fillStyle=color+'80'
    c.fillRect(x(p.at),top,1,bottom-top)
    put('tip',clock(p.at)+'\n'+T(metrics[metric][0])+'  '+format(p[metric],2,' '+unit))
    tip.hidden=false
    tip.style.left=Math.max(0,Math.min(w-tip.offsetWidth,x(p.at)+10))+'px'
  }
}
function draw(){
  if(page()!=='overview') return
  for (const k of keys) chart(k,true)
  chart(selected,false)
}
$('graph').onpointermove=e=>{hover=e.clientX-$('graph').getBoundingClientRect().left;chart(selected,false)}
$('graph').onpointerleave=()=>{hover=null;chart(selected,false)}
new ResizeObserver(draw).observe($('graph'))
for(const b of $('ranges').children) b.onclick=()=>{
  span=Number(b.dataset.seconds)
  for(const sibling of $('ranges').children) sibling.classList.toggle('selected',sibling===b)
  hover=null
  draw()
}

function facts(id,pairs) {
  $(id).replaceChildren(...pairs.map(([title,value])=>{
    const row=element('div')
    row.append(element('span',title),element('b',value))
    return row
  }))
}
function table(id,titles,items,msg=T('没有可用数据')) {
  if(!items.length) return $(id).replaceChildren(element('div',msg,'empty'))
  let root=$(id).querySelector('table')
  if (!root || root.dataset.titles!==titles.join()) {
    root=element('table')
    root.dataset.titles=titles.join()
    root.createTHead().insertRow().append(...titles.map(t=>element('th',t)))
    root.createTBody()
    $(id).replaceChildren(root)
  }
  const body=root.tBodies[0]
  while (body.rows.length>items.length) body.deleteRow(-1)
  items.forEach((values,i)=>{
    const tr=body.rows[i]??body.insertRow()
    values.forEach((value,j)=>{
      const cell=tr.cells[j]??tr.insertCell()
      if(typeof value==='object' && value!==null) {
        const p=value
        const button=cell.firstChild??element('button')
        if(!cell.firstChild) cell.append(button)
        if(button.textContent!==p.name) button.textContent=p.name
        button.onclick=()=>{processKey=sessionKey(p);location.hash='tasks';render()}
        tr.classList.toggle('picked',id==='processes' && sessionKey(p)===processKey)
      } else if (cell.textContent!==String(value)) cell.textContent=value
    })
  })
}
function displayTasks(l,compact,mono) {
  const t=l?.target
  const reason=!t?T('等待设备连接'):t.status==='disabled'?T('未选择进程。可在本机设备配置中设置 target。'):
    T('目标不存在或当前用户无权读取')
  const list=t?.items??[]
  const proc=list.find(x=>sessionKey(x.process)===processKey)??list[0]
  if(compact) {
    table('overviewTasks',[T('进程'),'PID','CPU','RSS',T('线程'),'FD'],list.slice(0,6).map(({process:p})=>
      [p,p.pid,pct(p.cpu_pct),mib(p.rss_kib),p.thread_count??'—',p.fd?.count??'—']),reason)
    return
  }
  if(proc) processKey=sessionKey(proc.process)
  put('filter',t?.by?t.by+' · '+t.value+(t.truncated?T(' · 已达显示上限'):''):T('未设置目标'))
  table('processes',[T('进程'),'PID',T('状态'),'CPU','RSS',T('线程'),T('FD 数 / 软限制'),T('次缺页/s'),T('主缺页/s'),T('所列线程')],
    list.map(({process:p,threads})=>[p,p.pid,p.state,pct(p.cpu_pct),mib(p.rss_kib),
      p.thread_count??'—',(p.fd?.status==='truncated'?T('已截断'):p.fd?.count??'—')+' / '+(p.fd?.soft_limit??'—'),
      format(p.minor_faults_s),format(p.major_faults_s),threads.length]),reason)
  const types=proc?.process.fd?.types, dma=types?.dma
  $('fdTypesPanel').hidden=!t?.dma
  if(t?.dma) {
    const count=n=>n??'—'
    const size=n=>mib(finite(n)?n/1024:null)
    facts('fdTypes',[
      [T('所选进程'),proc?.process.name??'—'],
      [T('DMA 引用 / 对象'),count(dma?.refs)+' / '+count(dma?.objects)],
      [T('该进程去重容量'),size(dma?.bytes)],
      [T('目标组去重容量'),t.dma.complete?size(t.dma.bytes):T('采样不完整')],
      [T('跨进程共享对象'),count(t.dma.shared)],
      ['Socket / Pipe',count(types?.socket)+' / '+count(types?.pipe)],
      ['anon_inode / memfd',count(types?.anon)+' / '+count(types?.memfd)],
      [T('设备路径 / 其他'),count(types?.device_path)+' / '+count(types?.other)]
    ])
  }
  const io=proc?.process.io
  $('processIoPanel').hidden=!io
  if(io) facts('processIo',[
    [T('所选进程'),proc.process.name],
    [T('计数器'),io.status==='denied'?T('权限不足'):io.status==='ok'?T('可读'):
      io.status==='partial'?T('采样不完整'):T('不可用')],
    ['read_bytes',speed(io.read_Bps)],['write_bytes',speed(io.write_Bps)],
    ['rchar',speed(io.rchar_Bps)],['wchar',speed(io.wchar_Bps)]
  ])
  const roll=proc?.process.rollup
  $('rollupPanel').hidden=!roll
  if(roll) facts('rollup',[
    [T('所选进程'),proc.process.name],['RSS',mib(proc.process.rss_kib)],
    ['PSS',roll.status==='pending'?T('等待读取'):roll.status==='denied'?T('权限不足'):
      roll.status==='ok'?mib(roll.pss_kib):T('不可用')],
    [T('私有页合计'),mib(roll.private_kib)],
    [T('汇总采样距今'),finite(roll.sample_ms)?format((mono-roll.sample_ms)/1000,1,' s'):'—']
  ])
  put('parent',proc?proc.process.name+' · PID '+proc.process.pid:'—')
  const switches=io?[T('主动切换/s'),T('非主动切换/s')]:[]
  table('threads',[T('线程'),'TID',T('状态'),'CPU',T('运行 ms/s'),T('就绪等待 ms/s'),...switches],
    (proc?.threads??[]).map(t=>[t.name,t.tid,t.state,pct(t.cpu_pct),format(t.running_ms_s,2),
      format(t.runnable_wait_ms_s,2),...(io?[format(t.switches?.voluntary_s),format(t.switches?.involuntary_s)]:[])]))
}
function hardware(l,r) {
  const mem=l?.memory
  facts('memory',[[T('总内存'),'MemTotal'],[T('可用内存'),'MemAvailable'],[T('页缓存'),'Cached'],
    [T('脏页'),'Dirty'],[T('正在回写'),'Writeback'],[T('可用交换空间'),'SwapFree'],
    [T('CMA 总量'),'CmaTotal'],[T('CMA 空闲'),'CmaFree']]
    .map(([label,k])=>{
      const n=mem?.[k+'_kib']
      return [label,finite(n)&&n<1024?format(n,0,' KiB'):mib(n)]
    }))
  facts('thermal',l?.thermal.length?l.thermal.map(t=>[t.name,format(t.celsius,1,' °C')]):[[T('可用温区'),'—']])
  put('model',r?r.soc.toUpperCase():T('通用 Linux'))
  const components=(r?.clocks??[]).map(c=>[c.kind.toUpperCase(),c.name,mhz(c.mhz),pct(c.busy_pct)])
  if(r) {
    for(const n of r.npu) components.push([T('NPU 负载'),n.id,'—',pct(n.pct)])
    components.push(['RGA',r.rga_driver??T('未报告版本'),'—',pct(r.rga_pct)])
  }
  table('devices',[T('模块'),T('设备 / 来源'),T('当前频率'),T('利用率')],components,T('未发现 Rockchip 设备树标识'))
  put('hwNotes',T('时钟不代表硬件忙碌度。驱动未暴露、无权限或格式不支持时显示 —。'))
  table('isp',[T('通道'),T('节点'),T('尺寸'),T('格式'),T('帧率'),T('累计帧'),T('累计丢帧')],(r?.isp??[]).map(item=>
    [item.name,item.node,item.size,item.format,format(item.fps,2),item.frames,item.loss]))
  table('disks',[T('设备'),T('读取'),T('写入')],(l?.disks??[]).map(d=>[d.name,speed(d.read_Bps),speed(d.write_Bps)]))
  table('net',[T('网卡'),T('接收'),T('发送')],(l?.network??[]).map(n=>[n.name,speed(n.rx_Bps),speed(n.tx_Bps)]))
}

let detail=null
const labels={threads:'线程调度',switches:'切换次数',io:'进程 I/O 速率',fd:'描述符与 DMA-BUF',
  pss:'PSS',devices:'设备统计',clients:'预览连接与写入',tcp:'TCP 连接',gpu:'GPU busy',bsp:'BSP'}
function renderDetail(){
  $('detailPanel').hidden=!detail
  if(!detail) return
  const list=$('detailList'),active=detail.active.length>0
  const signature=JSON.stringify([lang,$('device').value,detail.allowed,detail.active])
  if(list.dataset.key!==signature){
    const checked=[...list.querySelectorAll('input:checked')].map(x=>x.value)
    list.dataset.key=signature
    list.replaceChildren()
    for(const name of detail.allowed){
      const label=element('label'),box=element('input')
      box.type='checkbox'
      box.value=name
      box.disabled=active
      box.checked=(active?detail.active:checked).includes(name)
      label.append(box,T(labels[name]))
      list.append(label)
    }
  }
  $('detailToggle').disabled=!active && (state!=='live' || !!timing?.active)
  $('detailSeconds').disabled=active
  put('detailToggle',active?T('立即停止'):T('启动详情'))
  put('detailNote',active?T('剩余 ')+detail.left+' s':detail.shed?T('业务保护已回落'):
    T('采集会增加开销，同一设备的所有页面共享选择。'))
}
$('detailToggle').onclick=async()=>{
  const stream=events
  const names=[...$('detailList').querySelectorAll('input:checked')].map(x=>x.value)
  if(!names.length && !detail.active.length) return put('detailNote',T('无可用选项'))
  const action=detail.active.length?'0/off':$('detailSeconds').value+'/'+names.join(',')
  try{
    const res=await fetch('/detail/'+$('device').value+'/'+action,{method:'POST',headers:{'X-EdgeScope':'detail'}})
    if(!res.ok) throw Error('declined')
  } catch { if(stream===events) put('detailNote',T('操作未获确认，请检查连接')) }
}
let timing=null
function renderTiming(){
  renderDetail()
  put('policy',timing?T('按需追踪'):T('只读采集'))
  put('policyFoot',timing?T('EdgeScope · 已配置主动计时'):T('EdgeScope · 只读监测'))
  $('timing').hidden=!timing
  if(!timing) return
  const {active,reading:r,failed}=timing
  const ms=n=>format(n,2,' ms')
  const camera=rows.at(-1)?.camera
  const incompatible=detail?.active.length && !(timing.restricted && detail.active.join(',')==='clients')
  const blocked=!active && (incompatible || (timing.restricted && !camera?.timingSafe))
  const missingList=blocked && camera?.state==='live' && camera.preroll && camera.recording===false &&
    camera.clients===0 && !Array.isArray(camera.diagnostic?.clients)
  $('timeToggle').disabled=!active && (state!=='live' || blocked)
  put('timeToggle',active?T('立即停止'):T('开启计时')+' '+timing.seconds+' s')
  const note=state!=='live'?T('连接中断'):incompatible?T('请先停止其他详情'):missingList?T('请单开预览连接与写入，或检查 cameraDetail 和读取权限'):
    blocked?T('需等预录就绪、无事件写入且无预览连接'):failed?T('计时提前结束，请检查权限、进程与符号'):
    active?(r?T('剩余 ')+r.left+' s':T('等待探针数据')):T('按需启用，可能影响时延')
  put('timeStatus',note+(r?' · '+(active?'':T('上次采样 '))+clock(r.at):'')+
    (failed && timing.reason?' · '+T('保护条件')+' '+timing.reason:'')+
    (finite(r?.helper_cpu_pct)?' · '+T('计时助手 CPU')+' '+format(r.helper_cpu_pct,2,'%'):'')+
    (finite(r?.setup_ms)?' · '+T('挂载耗时')+' '+format(r.setup_ms,0,' ms'):'')+
    (r?.loss?' · '+T('追踪丢失，当前窗口无效'):''))
  facts('apiTimes',[['RKNN run',ms(r?.run_ms)],['RKNN get',ms(r?.get_ms)],
    [T('后处理耗时'),ms(r?.post_ms)],[T('其余耗时'),ms(r?.other_ms)]])
  facts('waitTimes',[[T('预处理至结果'),ms(r?.detect_ms)],[T('推理与后处理'),ms(r?.infer_ms)],
    [T('NPU 阻塞等待'),ms(r?.wait_ms)],[T('等待配对调用'),integer(r?.wait_calls)],
    [T('run 阻塞'),ms(r?.run_wait_ms)],[T('get 阻塞'),ms(r?.get_wait_ms)],
    [T('预处理至结果最大值'),ms(r?.detect_max_ms)],[T('后处理 CPU 估算'),ms(r?.post_cpu_ms)]])
  facts('jobTimes',[[T('成功调用'),r?.calls??'—'],[T('RGA 全设备忙碌估算'),pct(r?.rga)],
    [T('配对任务'),r?.jobs??'—']])
}
$('timeToggle').onclick=async()=>{
  const stream=events
  try {
    const action=timing.active?'stop':'start'
    const res=await fetch('/timing/'+$('device').value+'/'+action,{method:'POST',headers:{'X-EdgeScope':'timing'}})
    if(!res.ok) throw Error('declined')
  } catch { if(stream===events) put('timeStatus',T('操作未获确认，请检查连接')) }
}

function renderDiagnostics(d) {
  $('diagnostics').hidden=!d
  if(!d) return
  const w=d.writer??{},o=w.observer
  const ms=n=>format(n,2,' ms')
  const pair=(a,b)=>integer(a)+' / '+integer(b)
  const phases=[T('空闲'),T('写入中'),T('排空中'),T('已排空'),T('写入失败')]
  put('writePhase',(phases[w.phase]??T('写入统计不可用'))+(w.tid?' · TID '+w.tid:''))
  $('writePhase').classList.toggle('warning',w.phase===4 || w.rejected>0 || w.errors>0)
  facts('waitRows',[[T('待写包 / 上限'),pair(w.waiting,w.packet_limit||null)],
    [T('待写字节 / 上限'),pair(w.bytes,w.byte_limit||null)],[T('最早等待'),ms(w.oldest_ms)],
    [T('最长排队'),ms(w.max_wait_ms)],[T('入队速率'),speed(w.in_Bps)],[T('完成速率'),speed(w.done_Bps)]])
  facts('ioRows',[[T('入队 / 完成字节'),pair(w.in,w.done)],[T('当前消费'),ms(w.consume_ms)],
    [T('当前写入'),ms(w.io_ms)],[T('最长写入'),ms(w.max_io_ms)],
    [T('错误 / 容量拒绝'),pair(w.errors,w.rejected)],[T('写入代次'),w.phase?w.generation:'—']])
  facts('memRows',[[T('内核观测'),!o?(w.phase===0?'—':T('不可用')):o.saved?T('已保存'):T('实时')],
    [T('回收次数 / 页数'),pair(o?.count,o?.pages)],[T('累计回收'),ms(o?.reclaim_ms)],
    [T('最长回收'),ms(o?.max_ms)],[T('当前回收'),ms(o?.active_ms)],
    [T('正值 / 限速判断'),pair(o?.positive,o?.decisions)],
    [T('限速请求合计'),ms(o?.requested_ms)],[T('未配对回收'),integer(o?.unpaired)],
    [T('距首次回收'),ms(o?.first_reclaim_age_ms)],[T('距首次正值请求'),ms(o?.first_positive_age_ms)]])
  table('clients',['#','FD','RTSP',T('滞后帧'),T('滞后时间'),T('跳过'),T('淘汰'),'TCP Send-Q'],
    (d.clients??[]).map((x,index)=>['['+index+']',x.fd,x.mode==='changed'?T('连接已变化'):x.mode,
      x.outside?T('已越界'):integer(x.frames),ms(x.lag),integer(x.skip),integer(x.evict),
      format(x.send,0,' B')]),d.clients?T('当前没有 RTSP 客户端'):T('客户端详情不可用'))
}

function renderTcp(tcp){
  const history=!!tcp || (detail?.allowed?.includes('tcp') && windowRows().some(p=>p.tcp))
  if(!history && $('tcpPanel').hidden) return
  $('tcpPanel').hidden=!history
  $('tcpExport').disabled=!history
  if(!tcp) $('tcpRows').replaceChildren()
  put('tcpNote',tcp?tcp.status+' · '+T('连接编号仅本次有效，受限时间为窗口增量。'):T('采集已结束，可导出当前时间范围内的记录。'))
  if(!tcp) return
  table('tcpRows',['ID','RTSP','IP',T('来源'),T('状态'),'Send-Q (B)','RTT (ms)','cwnd (seg)',
    'notsent (B)',T('累计重传'),T('重传增量'),T('重传段/秒'),T('接收窗口受限 (µs)')],
    tcp.items.map(t=>[t.id,finite(t.client_index)?'['+t.client_index+']':'—',t.family,t.source,t.state,
      integer(t.send_bytes),format(t.rtt_ms,3),integer(t.cwnd_segments),integer(t.notsent_bytes),
      integer(t.retrans_total),integer(t.retrans_delta),format(t.retrans_s,3),integer(t.rwnd_delta_us)]),
    T('没有可显示的连接'))
}
$('tcpExport').onclick=()=>{
  const lines=windowRows().filter(p=>p.tcp).map(p=>JSON.stringify({session:p.session,seq:p.seq,...p.tcp}))
  if(!lines.length) return
  const link=element('a')
  const url=URL.createObjectURL(new Blob([lines.join('\n')+'\n'],{type:'application/x-ndjson'}))
  link.href=url
  link.download='edgescope-tcp-'+Date.now()+'.ndjson'
  link.click()
  setTimeout(()=>URL.revokeObjectURL(url),3000)
}
function renderStorage(c) {
  const s=c.storage
  const level=s?.level??'unknown'
  const labels={critical:T('存储异常'),warning:T('存储提醒'),unknown:T('存储状态待确认'),clear:T('存储检查正常')}
  const coverage={unsupported:T('当前版本未提供巡检数据'),unavailable:T('未取得归档巡检结果'),
    expired:T('归档巡检已过期'),fresh:T('受管归档巡检')}
  const issues=[]
  if(c.volume===2) issues.push(T('空间不足'))
  if(c.volume===3) issues.push(T('录像卷不可用'))
  if(![1,2,3].includes(c.volume)) issues.push(T('录像卷状态未知'))
  for(const [key,label] of [['receipts','坏回执'],['media','媒体异常'],['failed','失败回执'],
      ['holds','挂起任务'],['orphans','未归属段'],['conflicts','交付冲突']])
    if(s?.[key]>0) issues.push(T(label)+' '+s[key])
  if(s?.open && level==='unknown') issues.push(T('上次告警尚未确认解除'))
  if(s?.change==='cleared') issues.push(T('告警已解除'))
  $('storageAudit').dataset.level=level
  put('storageState',labels[level])
  put('storageIssues',issues.join(' · '))
  put('storageAge',(coverage[s?.state]??T('未取得归档巡检结果'))+
    (finite(s?.ageSeconds)?' · '+format(s.ageSeconds,0,' s'):''))
}

function cameraDetails(c) {
  $('camera').hidden=!c
  if (!c) return
  const text=n=>finite(n)?String(n):'—'
  const ms=n=>format(n,2,' ms')
  const label={waiting:T('等待业务快照'),stalled:T('快照超时'),invalid:T('数据不兼容'),offline:T('业务源已断开')}
  put('camState',c.state==='live'?'PID '+c.pid+T(' · 快照 ')+c.serial:label[c.state])
  const yesNo=x=>x==null?'—':x?T('是'):T('否')
  const volumes=[T('未知'),T('可写'),T('空间不足'),T('不可用')]
  renderStorage(c)
  const warn=c.state==='live' && (c.gate?.allowed===false || c.storage?.open || c.volume!==1 || [c.gaps,c.stale,c.mismatch,c.failed,c.encoder,c.returns,c.errors,c.refused].some(x=>x>0))
  $('camState').classList.toggle('warning',warn)
  if(warn) $('camState').append(' · '+T('请检查存储或异常计数'))
  facts('detection',[[T('采集轮次 / 检测代次'),text(c.epoch)+' / '+text(c.generation)],[T('其他匹配拒绝'),text(c.mismatch)],
    [T('源帧 → 就绪'),ms(c.ready)],[T('就绪 → 接受'),ms(c.lag)],[T('接收 / 接受'),text(c.received)+' / '+text(c.accepted)],
    [T('超龄拒绝'),text(c.stale)],[T('阳性'),text(c.positive)],[T('主路序号缺口'),text(c.gaps)]])
  const g=c.gate
  const reasons=['交付积压','写入停滞','空间不足','预录不足','冷却中','写段器容量']
  const state=!g||g.allowed==null?T('未知'):g.allowed?T('允许'):T('禁止')
  facts('recording',[[T('新开段准入'),state+(g?.mismatch?' · '+T('待同步'):'')],
    [T('监督器 / 录像器'),text(g?.wanted)+' / '+text(g?.applied)],
    [T('禁止时长'),format(g?.seconds,1,' s')],
    [T('未决段 / 字节'),text(c.storage?.orphans)+' / '+text(c.storage?.orphans==null?null:g?.bytes)],
    ...reasons.map((n,i)=>[T(n), (g?.blocked[i]?'● ':'')+text(g?.counters?.[i])]),
    [T('预录'),c.preroll==null?'—':c.preroll?T('已就绪'):T('未就绪')],
    [T('RTSP 客户 / 滞后包'),text(c.clients)+' / '+text(c.lagPackets)],[T('预览跳过'),text(c.skipped)],
    [T('可用空间'),format(c.free,0,' MiB')],[T('卷状态'),volumes[c.volume]??'—'],
    [T('事件录像'),yesNo(c.recording)],[T('写线程忙'),yesNo(c.busy)],
    [T('队列峰值'),finite(c.peak)?format(c.peak/1024,1,' KiB'):'—']])
  facts('delivery',[[T('封段 / 失败'),text(c.sealed)+' / '+text(c.failed)],[T('交付 / 待交付'),text(c.delivery)+' / '+text(c.pending)],
    [T('交付错误 / 重试'),text(c.errors)+' / '+text(c.retries)],[T('拒绝开段'),text(c.refused)],
    [T('编码 / 归还失败'),text(c.encoder)+' / '+text(c.returns)],[T('恢复次数'),text(c.recovery)]])
  put('camNote',c.state==='live'?T('结果年龄取最近一次有效接受的快照，速率按业务时间差分。'):
    T('相机业务暂无有效数据。系统与硬件采集独立运行。'))
}

function overview(l,r,current) {
  const cores=l?.cores??[]
  const mem=l?.memory
  const freq=k=>mhz(r?.clocks.find(c=>c.kind===k)?.mhz)
  const c=current?.camera
  cameraDetails(c)
  renderDiagnostics(c?.diagnostic)
  if(l) setupCards(['cpu','ram',r?'npu':'rx',l.thermal.length?'temp':'tx',...(c?['fps','hz','age','queue']:[])])
  else if(!keys.length) setupCards(['cpu','ram','rx','tx'])
  const meta={
    fps:T('完成帧 · ')+format(c?.seconds,1,T(' 秒窗口')),hz:T('已接受结果 / 秒'),age:T('源帧 → 主进程接受'),queue:T('已入队的有效载荷'),
    cpu:cores.length+T(' 个逻辑核'), ram:gib(mem?.MemAvailable_kib)+T(' 可用'),
    temp:(l?.thermal??[]).find(t=>t.celsius===current?.temp)?.name??T('温区未报告'),
    npu:freq('npu')+(r?.npu?.length>1?T(' · 最忙核心'):''),
    rx:T('网卡合计 · 排除回环'),tx:T('网卡合计 · 排除回环')
  }
  for(const b of $('cards').children){
    const key=b.dataset.key
    b.setAttribute('aria-pressed',String(key===selected))
    let val=current?.[key],unit=metrics[key][1]
    if((unit==='KiB/s' || unit==='KiB') && val>=1024){val/=1024;unit=unit.replace('KiB','MiB')}
    put('value-'+key,format(val))
    put('unit-'+key,unit)
    put('detail-'+key,l?meta[key]:T('等待设备采样'))
  }
  put('count',cores.length?cores.length+T(' 核'):'—')
  const list=$('coreRows')
  if(list.children.length!==cores.length) {
    list.replaceChildren(...cores.map(()=>{
      const div=element('div',undefined,'core')
      div.innerHTML='<span></span><progress max="100"></progress><span></span><span></span>'
      return div
    }))
  }
  cores.forEach((core,i)=>{
    const [label,meter,v,f]=list.children[i].children
    label.textContent='CPU '+core.id
    meter.setAttribute('aria-label',label.textContent)
    meter.value=core.busy_pct??0
    v.textContent=pct(core.busy_pct)
    f.textContent=mhz(core.mhz)
  })
  facts('socRows',r?[[T('GPU 频率'),freq('gpu')],[T('DMC 频率'),freq('dmc')],[T('RGA 负载'),pct(r.rga_pct)]]:
    [[T('上下文切换'),format(l?.switches_s,0,' /s')],[T('可用内存'),gib(mem?.MemAvailable_kib)],[T('脏页'),mib(mem?.Dirty_kib)]])
  displayTasks(l,true)
  const isp=r?.isp??[]
  put('pathHeading',isp.length?T('ISP 输出'):T('网络吞吐'))
  if (isp.length) {
    $('paths').replaceChildren(...isp.map(item=>{
      const row=element('div',undefined,'path'), a=element('div'), b=element('div')
      a.append(element('b',item.name.replace('rkisp_','')),element('span',item.size+' · '+item.format))
      b.append(element('b',format(item.fps,1,' fps')),element('span',T('累计丢帧 ')+item.loss))
      row.append(a,b)
      return row
    }))
  } else table('paths',[T('网卡'),T('接收'),T('发送')],(l?.network??[]).filter(n=>n.name!=='lo').slice(0,4).map(n=>[n.name,speed(n.rx_Bps),speed(n.tx_Bps)]))
  draw()
}

function growthNotice(hints) {
  const rows=Array.isArray(hints)?hints:[]
  $('growth').hidden=!rows.length
  if(!rows.length) return
  const metric={fd:'FD',objects:T('DMA 对象数'),bytes:T('DMA 容量')}
  const lines=rows.map(h=>{
    const fmt=v=>h.metric==='bytes'?mib(v/1024):v
    const value=h.unconfirmed?T('上次告警尚未确认解除'):fmt(h.base)+' → '+fmt(h.current)
    return 'PID '+h.pid+' · '+metric[h.metric]+' · '+value
  })
  put('growth',T('资源持续增长，请核对业务负载与释放情况。')+' '+lines.join(' | '))
}

function observer(s,impact){
  const o=s?.observer
  $('observer').hidden=!o
  if(!o) return
  const us=o.wall_us??{}
  put('directCost','PID '+o.pid+' · CPU '+format(o.cpu_pct,3,'%')+' · RSS '+format(o.rss_kib/1024,2,' MiB')+
    ' · HWM '+format(o.hwm_kib/1024,2,' MiB')+' · '+format(o.interval_ms,0,' ms')+
    ' · '+T('超期次数')+' '+o.overruns+' · '+format(o.previous_bytes,0,' B'))
  put('stageCost','Linux / SoC / BSP / Camera / TCP (µs)   '+['linux','chip','bsp','camera','tcp'].map(k=>format(us[k],0)).join(' / '))
  const note={invalid:'负载变化或缺测，不能比较',pending:'建立对照中',during:'采集中',recovering:'恢复观察中',complete:'窗口结束'}
  put('compareNote',impact?impact.selection+' · '+T(note[impact.state]):T('开启详情后对照业务变化'))
  const holder=$('impact')
  holder.replaceChildren()
  if(!impact?.delta) return
  const fields=['fps','hz','age','cpu','wait','vol','inv']
  const rows=[['before','开启前'],['during','观测中'],['after','恢复后'],['delta','观测中减开启前']]
  table('impact',[T('窗口'),'n','fps','Hz',T('结果年龄')+' ms','CPU %','Wait ms/s','VCS/s','IVCS/s'],
    rows.filter(([k])=>impact[k]).map(([k,label])=>[T(label),impact[k].n??'—',
      ...fields.map(f=>format(impact[k][f],3))]))
}
function render() {
  const data=view(), s=data.sample, l=s?.linux, r=s?.rockchip
  const latest=data.rows.at(-1)
  const live=state==='live' && !!sample
  const section=page()
  const profile=$('device').selectedOptions[0]?.textContent??'—'
  put('node',profile)
  put('kernel',s?'Linux '+s.host.kernel:T('等待连接'))
  put('arch',s?.host.arch??'')
  const label=[r?.soc.toUpperCase()??s?.host.platform?.compatible,s?.host.arch,s?'Linux '+s.host.kernel:null,
    l?.target.value||null].filter(Boolean)
  put('subtitle',label.join('  ·  ')||T('当前没有实时样本'))
  put('status',state==='offline'?T('连接中断'):!live?T('正在连接'):frozen?T('已暂停'):T('实时更新'))
  put('now',s && latest?clock(latest.at):'--:--:--')
  $('signal').className=state==='offline'?'off':live&&!frozen?'on':''
  $('notice').hidden=state!=='offline'
  growthNotice(l?.target?.growth)
  put('notice',frozen?T('采集已断开，当前显示暂停时的历史快照。正在重连。'):
    T('连接中断，正在重试。历史曲线已保留。请检查 SSH 别名和采集器路径。'))
  $('pause').disabled=!live && !frozen
  $('export').disabled=!data.rows.length
  renderTiming()
  observer(s,latest?.impact)
  renderTcp(s?latest?.tcp:null)
  if(section==='tasks') displayTasks(l,false,s?.mono_ms)
  else if(section==='hardware') hardware(l,r)
  else overview(l,r,s?latest:null)
}
function navigate(){
  for(const a of document.querySelectorAll('nav [data-page]')){
    const current=a.dataset.page===page()
    a.classList.toggle('current',current)
    $(a.dataset.page).hidden=!current
    if(current) put('title',a.textContent)
  }
  window.scrollTo(0,0)
  render()
}
function pauseLabel() {
  $('pause').innerHTML=frozen?icon('play')+T('继续刷新'):icon('pause')+T('暂停刷新')
}
$('pause').onclick=()=>{
  frozen=frozen?null:{sample,rows:rows.slice()}
  pauseLabel()
  render()
}
$('export').onclick=()=>{
  const fields=['seq','mono','cpu','ram','npu','temp','rx','tx','reads','writes']
  let headers='time_utc,session,seq,mono_ms,cpu_pct,memory_pct,npu_peak_pct,temp_max_c,rx_KiB_s,tx_KiB_s,read_KiB_s,write_KiB_s'
  const data=windowRows(), camera=data.some(p=>p.camera)
  if(camera) headers+=',main_fps,accepted_hz,age_ms,ready_ms,lag_ms,queue_bytes,stale,gaps,encoder_failures,return_failures,result_source_ns,result_ready_ns,result_accept_ns,storage_level,audit_age_s,invalid_receipts,invalid_media,failed_receipts,delivery_holds,orphan_groups,delivery_conflicts'
  const probes=data.some(p=>p.timing)?['calls','run_ms','get_ms','post_ms','post_cpu_ms','detect_ms','infer_ms','other_ms','wait_ms','rga','jobs','run_wait_ms','get_wait_ms','wait_calls','detect_max_ms']:[]
  if(probes.length) headers+=','+probes.map(k=>'probe_'+k).join(',')
  const csv=[headers,...data.map(p=>{
    const c=p.camera??{}
    const cells=fields.map(k=>p[k])
    if(camera) cells.push(p.fps,p.hz,p.age,c.ready,c.lag,c.queue,c.stale,c.gaps,c.encoder,c.returns,
      c.result?.source,c.result?.ready,c.result?.accept,
      ({clear:0,warning:1,critical:2})[c.storage?.level],c.storage?.ageSeconds,
      c.storage?.receipts,c.storage?.media,c.storage?.failed,c.storage?.holds,
      c.storage?.orphans,c.storage?.conflicts)
    cells.push(...probes.map(k=>p.timing?.[k]))
    return [new Date(p.at).toISOString(),p.session,...cells.map(x=>finite(x) || (typeof x==='string' && /^\d{1,20}$/.test(x))?x:'')].join(',')
  })].join('\r\n')
  const link=element('a')
  const url=URL.createObjectURL(new Blob([csv],{type:'text/csv;charset=utf-8'}))
  link.href=url
  link.download='edgescope-'+$('device').value+'-'+Date.now()+'.csv'
  link.click()
  setTimeout(()=>URL.revokeObjectURL(url),3000)
}
function connect(){
  events?.close()
  detail=null
  timing=null
  rows=[]
  sample=frozen=null
  selected='cpu'
  processKey=''
  keys=[]
  hover=null
  received=0
  state='connecting'
  pauseLabel()
  render()
  const stream=new EventSource('/stream/'+$('device').value)
  events=stream
  const on=(event,fn)=>stream.addEventListener(event,e=>{
    if(stream===events) fn(JSON.parse(e.data))
  })
  on('timing',data=>{timing=data;renderTiming()})
  on('detail',data=>{detail=data;renderDetail()})
  on('snapshot',packet=>{
    detail=packet.detail??null
    timing=packet.timing??null
    rows=packet.history
    state=packet.state
    sample=packet.latest
    received=Date.now()
    render()
  })
  on('sample',({point,packet})=>{
    if(rows.at(-1)?.at>point.at) rows=[]
    rows.push(point)
    while(rows.length>901 || point.at-rows[0].at>900000) rows.shift()
    const changed=state!=='live'
    state='live'
    received=Date.now()
    sample=packet
    if(!frozen || changed) render()
  })
  on('status',s=>{state=s;render()})
  stream.onerror=()=>{if(stream===events){state='offline';render()}}
}
setInterval(()=>{
  if(state==='live' && Date.now()-received>6000) {state='offline';render()}
},1000)
$('device').onchange=connect
window.addEventListener('hashchange',navigate)
let inventory=[]
function renameDevices(){
  for(const option of $('device').options) {
    const data=inventory.find(d=>d.id===option.value)
    option.textContent=lang==='en' ? data.labelEn || data.label : data.label
  }
}
setupLanguage(()=>{
  keys=[]
  renameDevices()
  pauseLabel()
  navigate()
})
navigate()
fetch('/devices').then(resp=>resp.json()).then(devices=>{
  inventory=devices
  for(const d of devices) $('device').add(new Option(d.label,d.id))
  renameDevices()
  connect()
}).catch(()=>{state='offline';render()})
