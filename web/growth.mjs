// Gateway only. Seven independent refreshes per counter, at most 32 tasks.
// These are investigation hints, never an instruction to kill a process.
const thresholds={fd:6, objects:4, bytes:1024*1024}
const valid=n=>Number.isSafeInteger(n)&&n>=0

class Trend {
  window=[]
  skip=2
  recovered=0
  gap() {
    this.window=[]
    this.recovered=0
    this.unknown=true
  }
  add(at,value,minimum) {
    if(!valid(value)) { this.gap(); return }
    if(this.skip) { --this.skip; return }
    this.unknown=false
    this.latest=value
    if(this.alert) {
      this.recovered=value<=this.alert.base?this.recovered+1:0
      if(this.recovered<2) return
      this.alert=null
      this.window=[]
    }
    const w=this.window
    w.push({at,value})
    if(w.length>7) w.shift()
    if(w.length<7 || at-w[0].at<30000 || value-w[0].value<minimum) return
    let rises=0
    for(let i=1;i<w.length;i++) {
      if(w[i].value<w[i-1].value) return
      if(w[i].value>w[i-1].value) rises++
    }
    if(rises>=4) this.alert={base:w[0].value,since:w[0].at,raised:at}
  }
}

class ProcessWindow {
  trends=new Map()
  constructor(pid,start) {
    this.pid=pid
    this.start=start
  }
  missing() {
    for(const trend of this.trends.values()) trend.gap()
  }
  read(fd,now) {
    const at=fd?.sample_ms
    if(!valid(at)||at>now||now-at>7500||fd.status!=='ok') { this.missing(); return }
    if(this.at!==undefined) {
      if(at-this.at<5000) return
      if(at-this.at>7500) this.missing()
    }
    this.at=at
    const dma=fd.types?.dma
    const values={fd:fd.count,objects:dma?.complete?dma.objects:null,bytes:dma?.complete?dma.bytes:null}
    for(const [key,minimum] of Object.entries(thresholds)) {
      if(!this.trends.has(key) && !valid(values[key])) continue
      if(!this.trends.has(key)) this.trends.set(key,new Trend())
      this.trends.get(key).add(at,values[key],minimum)
    }
  }
  warnings() {
    const result=[]
    for(const [metric,t] of this.trends) {
      if(t.alert) result.push({pid:this.pid,start:this.start,metric,...t.alert,
        current:t.unknown?null:t.latest,unconfirmed:t.unknown})
    }
    return result
  }
}

export class Growth {
  tasks=new Map()
  update(session,target,now) {
    if(session!==this.session) {
      this.tasks.clear()
      this.session=session
    }
    const next=new Map()
    for(const item of target.items.slice(0,32)) {
      const p=item?.process
      if(!valid(p?.pid)||typeof p.start_ticks!=='string'||!/^\d{1,20}$/.test(p.start_ticks)) continue
      const prior=this.tasks.get(p.pid)
      const task=prior?.start===p.start_ticks?prior:new ProcessWindow(p.pid,p.start_ticks)
      task.read(p.fd,now)
      next.set(p.pid,task)
    }
    // A target may disappear briefly on a permission or membership error.
    // Retain unresolved alerts while there is room, never across PID reuse.
    for(const [pid,t] of this.tasks) {
      if(next.size===32) break
      if(!next.has(pid) && t.warnings().length) {
        t.missing()
        next.set(pid,t)
      }
    }
    this.tasks=next
    return [...next.values()].flatMap(t=>t.warnings())
  }
}
