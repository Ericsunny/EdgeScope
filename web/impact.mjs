// Three small windows of camera producer counters. Keep the comparison at
// the subscriber so a basic agent never walks tasks for historical analysis.
const faults=['gaps','stale','encoder_failures','return_failures','failed','recovery_count']
function row(s){
  const c=s.camera,f=c?.frame,a=f?.result_age
  if(!f || !c.instance || !c.recorder || f.phase!==2 || f.health!==1 ||
      f.preroll_ready!==1 || c.closing || f.throttled || f.busy || f.event ||
      s.shed || !Number.isSafeInteger(f.completed) || !Number.isSafeInteger(f.accepted) ||
      !Number.isFinite(f.clients) || !faults.every(k=>Number.isSafeInteger(f[k])) ||
      !(+f.sent_ns>0) || !(+c.now_ns>=+f.sent_ns && c.now_ns-f.sent_ns<2e9) ||
      !(a?.accept_ns===f.valid_ns && +a.accept_ns>0 && c.now_ns-a.accept_ns<=2e9 &&
        +c.now_ns>=+a.accept_ns && +a.src_to_accept_ns>0)) return null
  const ids=s.linux.target.items.map(({process:p})=>[p.pid,p.start_ticks]).sort()
  const temperatures=s.linux.thermal.map(t=>t.celsius).filter(Number.isFinite)
  const threads=s.linux.target.items.flatMap(i=>i.threads??[])
  const sum=fn=>threads.length && threads.every(t=>Number.isFinite(fn(t))) ?
    threads.reduce((n,t)=>n+fn(t),0):null
  return {key:JSON.stringify([c.instance,c.owner,c.recorder,f.epoch,f.generation,f.clients,
      f.opened,f.admission,c.admission,ids]),t:+f.sent_ns/1e9,frames:f.completed,hz:f.accepted,
    age:+a.src_to_accept_ns/1e6,errors:faults.map(k=>f[k]),cpu:s.observer?.cpu_pct,
    temp:temperatures.length?Math.max(...temperatures):null,
    wait:sum(t=>t.runnable_wait_ms_s),vol:sum(t=>t.switches?.voluntary_s),
    inv:sum(t=>t.switches?.involuntary_s)}
}
function summarize(rows){
  const first=rows[0],last=rows.at(-1)
  if(rows.length<3 || !first || !last || last.t<=first.t || rows.includes(null)) return null
  // Rate fields cover the preceding interval. The first interval is outside
  // the comparison window or still waiting for its initial baseline.
  const mean=k=>{
    const data=k==='age'?rows:rows.slice(1)
    return data.every(r=>Number.isFinite(r[k]))?data.reduce((n,r)=>n+r[k],0)/data.length:null
  }
  return {n:rows.length,fps:(last.frames-first.frames)/(last.t-first.t),
    hz:(last.hz-first.hz)/(last.t-first.t),age:mean('age'),cpu:mean('cpu'),
    wait:mean('wait'),vol:mean('vol'),inv:mean('inv')}
}
export class Impact {
  constructor(){
    this.base=[]
    this.run=[]
    this.after=[]
  }
  step(s,active=s.modules){
    const item=row(s)
    if(active){
      if(!this.running){
        this.before=this.base.slice()
        this.run=[]
        this.after=[]
        this.selection=active
        this.invalid=false
      }
      this.running=true
      this.base=[]
      if(active!==this.selection || this.run.length>=90) this.invalid=true
      else this.run.push(item)
    }else{
      this.running=false
      this.base.push(item)
      if(this.base.length>10) this.base.shift()
      if(this.run.length && this.after.length<10) this.after.push(item)
    }
    if(!this.run.length) return null
    const all=[...this.before,...this.run,...this.after],first=all[0]
    const out={selection:this.selection,before:summarize(this.before),during:summarize(this.run),
      after:summarize(this.after),state:'pending'}
    if(this.invalid || this.before.length<3 || all.some((x,i)=>{
      const prev=all[i-1]
      return !x || x.key!==first.key || x.temp==null || x.temp>=75 ||
        Math.abs(x.temp-first.temp)>5 || x.errors.some((v,j)=>v!==first.errors[j]) ||
        (i && (x.t<=prev.t || x.t-prev.t>1.8 || x.frames<prev.frames || x.hz<prev.hz))
    })){
      out.state='invalid'
      return out
    }
    if(!out.during) return out
    out.state=this.after.length>=5?'complete':this.running?'during':'recovering'
    out.delta={}
    for(const k of ['fps','hz','age','cpu','wait','vol','inv'])
      out.delta[k]=[out.before[k],out.during[k]].every(Number.isFinite)?out.during[k]-out.before[k]:null
    return out
  }
}
