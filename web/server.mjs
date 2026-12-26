import { createServer } from 'node:http'
import { readFileSync } from 'node:fs'
import { fileURLToPath } from 'node:url'
import { resolve } from 'node:path'
import { profiles, Relay } from './relay.mjs'

export const address = '127.0.0.1'
export const port = 18369
const host = address+':'+port
const origin = 'http://'+host

// Optional bookmark handoff only. Never forward control requests or SSE.
export const bookmarkPort=18368
export function createBookmark(){
  return createServer((req,res)=>{
    res.setHeader('Cache-Control','no-store')
    res.setHeader('Referrer-Policy','no-referrer')
    if(req.headers.host!==address+':'+bookmarkPort) res.writeHead(403)
    else if(req.method!=='GET' && req.method!=='HEAD') res.writeHead(405)
    else if(!/^\/(?:\?lang=(?:en|zh-CN))?$/.test(req.url)) res.writeHead(404)
    else res.writeHead(302,{Location:origin+req.url})
    res.end()
  })
}

export function createMonitor(devices, factory=profile=>new Relay(profile)) {
  const inventory = JSON.stringify([...devices.values()].map(({id,label,labelEn})=>({id,label,labelEn})))
  const relays = new Map([...devices].map(([id,d])=>[id,factory(d)]))
  const assets = new Map()
  for (const [name,mime] of [['index.html','text/html'],['style.css','text/css'],
      ['locale.mjs','text/javascript'],['app.js','text/javascript'],['logo.svg','image/svg+xml'],
      ['analysis.html','text/html'],['analysis.mjs','text/javascript'],
      ['frame-pair.mjs','text/javascript'],['frame-trace.mjs','text/javascript'],
      ['frame-panel.mjs','text/javascript'],
      ['stats.mjs','text/javascript'],['analysis.css','text/css']]) {
    const file = readFileSync(new URL('./public/'+name,import.meta.url))
    assets.set(name==='index.html'?'/':'/'+name,{file,mime})
  }
  const server = createServer((req,res)=>{
    const reply = (status,body='',mime='text/plain')=>{
      res.writeHead(status,{'Content-Type':mime+'; charset=utf-8'})
      res.end(body)
    }
    res.setHeader('Cache-Control','no-store')
    res.setHeader('X-Content-Type-Options','nosniff')
    res.setHeader('Cross-Origin-Resource-Policy','same-origin')
    res.setHeader('Content-Security-Policy',"default-src 'self'; object-src 'none'; frame-ancestors 'none'; base-uri 'none'; form-action 'none'")
    const h=req.headers
    if (h.host!==host || (h.origin && h.origin!==origin)) return reply(403)
    if (req.method==='POST') {
      const op=/^\/timing\/([A-Za-z0-9._-]+)\/(start|stop)$/.exec(req.url)
      const detail=/^\/detail\/([A-Za-z0-9._-]+)\/(\d{1,2})\/([a-z,]+)$/.exec(req.url)
      if (!op && !detail) return reply(405)
      if (h.origin!==origin || h['x-edgescope']!==(detail?'detail':'timing') ||
          (h['sec-fetch-site'] && h['sec-fetch-site']!=='same-origin') ||
          h['transfer-encoding'] || Number(h['content-length']??0)!==0) return reply(403)
      if(detail){
        const r=relays.get(detail[1])
        if(!r?.profile.allowed) return reply(404)
        const stop=detail[2]==='0' && detail[3]==='off'
        return reply(r.setDetail(stop?[]:detail[3].split(','),Number(detail[2]))?204:409)
      }
      const r=relays.get(op[1])
      if(!r?.profile.timing) return reply(404)
      if(op[2]==='stop') r.stopTiming()
      else if(!r.startTiming()) return reply(409)
      return reply(204)
    }
    if (req.method!=='GET') return reply(405)
    const page=req.url.replace(/^(\/|\/analysis\.html)\?lang=(?:en|zh-CN)$/, '$1')
    if (['cross-site','same-site'].includes(h['sec-fetch-site']) &&
        !(['/', '/analysis.html'].includes(page) && h['sec-fetch-mode']==='navigate')) return reply(403)
    if (req.url==='/devices') return reply(200,inventory,'application/json')
    const asset=assets.get(page)
    if (asset) return reply(200,asset.file,asset.mime)
    const match=/^\/stream\/([A-Za-z0-9._-]+)$/.exec(req.url)
    const relay=match && relays.get(match[1])
    if (!relay) return reply(404)
    if (relay.clients.size>=8) return reply(503)
    res.writeHead(200,{'Content-Type':'text/event-stream; charset=utf-8','Connection':'keep-alive'})
    relay.join(res)
  })
  server.shutdown=()=>{
    server.close()
    for (const r of relays.values()) {
      for (const client of r.clients) client.end()
      r.clients.clear()
      r.stop()
    }
  }
  return server
}

if (process.argv[1] && resolve(process.argv[1])===fileURLToPath(import.meta.url)) {
  const args = process.argv.slice(2)
  if (args.length===1 && (args[0]==='--version' || args[0]==='-V')) {
    let version='0.0.0-dev'
    try { version=readFileSync(new URL('../VERSION',import.meta.url),'utf8').trim() || version } catch {}
    console.log('edgescope-gateway '+version)
  } else {
  if (args.length && (args.length!==2 || args[0]!=='--config'))
    throw Error('Usage: node web/server.mjs [--config devices.json] [--version]')
  const config = args.length ? JSON.parse(readFileSync(args[1],'utf8').replace(/^\uFEFF/,''))
    : {devices:[{id:'linux',label:'Local Linux',local:true}]}
  const server=createMonitor(profiles(config))
  server.listen(port,address,()=>{
    console.log('EdgeScope  '+origin)
    if(config.redirectS22===true){
      const bookmark=createBookmark()
      bookmark.on('error',err=>console.error('Bookmark redirect unavailable',err.code))
      bookmark.listen(bookmarkPort,address)
      server.once('close',()=>bookmark.close())
    }
  })
  process.once('SIGINT',server.shutdown)
  process.once('SIGTERM',server.shutdown)
}
  }
