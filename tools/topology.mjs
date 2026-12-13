// Offline media-ctl -p capture. Pad names are scoped to a single controller.
// Count each directed edge once, even when both pad listings include it.
export function topology(text){
  const entities=new Map(),links=new Map()
  let current,pad
  const check=value=>{if(!value)throw Error('Invalid or incomplete media graph')}
  const lines=text.split(/\r?\n/)
  check(lines.length<=100000)
  for(const raw of lines){
    const line=raw.trim()
    let m
    if((m=/^- entity (\d+): (.+) \((\d+) pads?, (\d+) links?\)$/.exec(line))){
      check(!entities.has(m[2])&&entities.size<1024)
      current={id:Number(m[1]),name:m[2],expected:Number(m[3]),linkCount:Number(m[4]),pads:[]}
      entities.set(current.name,current)
      pad=null
    }else if((m=/^pad(\d+): (Source|Sink)\b/.exec(line))){
      check(current&&Number(m[1])===current.pads.length)
      pad={id:Number(m[1]),kind:m[2]}
      current.pads.push(pad)
    }else if((m=/^\[fmt:([^\s\]]+)/.exec(line))){
      check(pad)
      pad.format=m[1]
    }else if((m=/^(->|<-) "(.+)":(\d+) \[([^\]]*)\]$/.exec(line))){
      check(pad)
      const local=[current.name,pad.id],peer=[m[2],Number(m[3])]
      const [source,sink]=m[1]==='->'?[local,peer]:[peer,local]
      const key=JSON.stringify([source,sink]), enabled=m[4].split(/[, ]+/).includes('ENABLED')
      check(!links.has(key)||links.get(key).enabled===enabled)
      links.set(key,{source,sink,enabled})
    }else check(!/^(?:- entity |pad\d+:|->|<-)/.test(line))
  }
  check(entities.size>0)
  for(const entity of entities.values())check(entity.pads.length===entity.expected)
  for(const {source:[a,x],sink:[b,y]} of links.values())
    check(entities.get(a)?.pads[x]?.kind==='Source'&&entities.get(b)?.pads[y]?.kind==='Sink')
  const edges=[...links.values()]
  const degree=new Map()
  for(const edge of edges)for(const [name] of [edge.source,edge.sink])
    degree.set(name,(degree.get(name)??0)+1)
  for(const entry of entities.values()) check((degree.get(entry.name)??0)===entry.linkCount)
  return {schema:'edgescope/topology/1',entities:[...entities.values()],links:edges,
    enabled:edges.filter(e=>e.enabled).length}
}
