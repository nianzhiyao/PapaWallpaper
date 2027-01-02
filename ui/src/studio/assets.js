import { inspectGlb } from './glb.js'

const types = {
  glb:'model/gltf-binary', png:'image/png', jpg:'image/jpeg', jpeg:'image/jpeg', webp:'image/webp',
  mp3:'audio/mpeg', wav:'audio/wav', ogg:'audio/ogg'
}
const begin='<!--cc-studio-v1:begin--><script type="application/json" id="cc-studio-assets-v1">'
const end='<!--cc-studio-v1:end-->'
const MiB=1024*1024
let runtime
export const loadPlayer=async()=>{runtime=(await import('virtual:cc-model-player')).default}
export function emptyStudio(){
  return {files:[],stage:{model:'',background:'mist',clip:0,speed:1,repeat:true,cues:{}}}
}
export function sizeText(size){
  return size>=MiB?(size/MiB).toFixed(1)+' MB':Math.max(1,Math.round(size/1024))+' KB'
}
function check(name,size,files){
  if(typeof name!=='string'||!name.trim()||name.length>96||/[<>\\/"'&\x00-\x1f]/.test(name))throw Error('文件名过长或含特殊字符，请重命名')
  const ext=name.split('.').pop().toLowerCase()
  if(!Object.hasOwn(types,ext))throw Error('请选择 GLB、PNG、JPG、WebP、MP3、WAV 或 OGG')
  if(files.some(f=>f.name.toLowerCase()===name.toLowerCase()))throw Error(name+' 已存在，请先改名')
  if(!size||size>16*MiB)throw Error('单个素材应大于 0 且不超过 16 MB')
  if(files.length>=32||files.reduce((n,f)=>n+f.size,0)+size>24*MiB)throw Error('每个作品最多 32 个素材、总计 24 MB')
  return types[ext]
}
function fileFrom(name,b64,files,source) {
  if(typeof b64!=='string'||b64.length>22369624||b64.length%4)throw Error('素材数据不完整')
  const size=b64.length*3/4-(b64.endsWith('==')?2:b64.endsWith('=')?1:0)
  const mime=check(name,size,files)
  const kind=mime.startsWith('model/')?'glb':mime.split('/')[0]
  if(!source){
    const raw=atob(b64)
    if(raw.length!==size)throw Error('素材数据不正确')
    source=new ArrayBuffer(size)
    const bytes=new Uint8Array(source)
    for(let i=0;i<raw.length;i++)bytes[i]=raw.charCodeAt(i)
  }
  const info=kind==='glb'?inspectGlb(source):null
  return {name,b64,size,kind,mime,info}
}
export async function readAssets(selected,existing){
  const files=[...existing]
  for(const f of selected){
    check(f.name,f.size,files)
    const bytes=new Uint8Array(await f.arrayBuffer())
    const parts=[]
    for(let i=0;i<bytes.length;i+=24576)parts.push(btoa(String.fromCharCode(...bytes.subarray(i,i+24576))))
    files.push(fileFrom(f.name,parts.join(''),files,bytes.buffer))
  }
  return files
}
export function readStudio(html){
  const start=html.indexOf(begin)
  if(start<0)return {html,...emptyStudio()}
  const offset=start+begin.length, close=html.indexOf('</script>',offset), last=html.indexOf(end,close)
  if(close<offset||last<close)throw Error('作品内的素材区不完整，原文件仍保留')
  const data=JSON.parse(html.slice(offset,close))
  if(!Array.isArray(data.files))throw Error('素材列表无法读取')
  return restoreAssets(html.slice(0,start)+html.slice(last+end.length),data)
}
export function restoreAssets(html,data){
  const files=[]
  for(const f of data.files)files.push(fileFrom(f.name,f.b64,files))
  const stage=emptyStudio().stage
  const old=data.stage||{}
  if(files.some(f=>f.kind==='glb'&&f.name===old.model))stage.model=old.model
  if(['mist','sand','night','clear'].includes(old.background))stage.background=old.background
  if([.25,.5,1,1.5,2].includes(old.speed))stage.speed=old.speed
  stage.repeat=old.repeat!==false
  if(Number.isInteger(old.clip)&&old.clip>=0&&old.clip<files.find(f=>f.name===stage.model)?.info?.clips.length)stage.clip=old.clip
  const clips=files.find(f=>f.name===stage.model)?.info?.clips||[]
  for(let i=0;i<clips.length;i++){
    const cue=old.cues?.[i]
    if(Number.isFinite(cue?.time)&&cue.time>=0&&cue.time<1e7&&files.some(f=>f.kind==='audio'&&f.name===cue.name))
      stage.cues[i]={name:cue.name,time:cue.time}
  }
  return {files,stage,html}
}

const bridge = '('+function(){
  const node=document.getElementById('cc-studio-assets-v1')
  const data=JSON.parse(node.textContent)
  if(data.stage.model)node.ccModelData=data
  window.ccAssets=Object.freeze({
    list:()=>data.files.map(f=>f.name),
    url:name=>{
      const f=data.files.find(a=>a.name===name)
      return f?'data:'+f.mime+';base64,'+f.b64:''
    }
  })
  document.addEventListener('DOMContentLoaded',()=>{
    for(const tag of document.querySelectorAll('img[data-cc-asset],audio[data-cc-asset]')){
      const url=window.ccAssets.url(tag.dataset.ccAsset)
      if(url)tag.src=url
    }
    const media=[...document.querySelectorAll('audio[data-cc-asset]')]
    if(!media.length)return
    function sync(s){
      for(const el of media){
        if(typeof s.muted==='boolean')el.muted=s.muted
        if(typeof s.volume==='number')el.volume=Math.min(1,Math.max(0,s.volume/100))
        if(s.paused)el.pause()
      }
    }
    if(window.parent!==window||window.ccwall)sync({muted:true})
    window.ccwall?.onState?.(sync)
    window.addEventListener('message',e=>{
      if(e.source===window.parent&&e.data?.__ccwallScene&&e.data.type==='state')sync(e.data)
    })
  },{once:true})
}.toString()+')()'
export function packStudio(html,{files,stage}){
  if(!files.length)return html
  if(stage.model&&!runtime)throw Error('模型播放器尚未加载，请稍后再保存')
  if(html.includes(begin))throw Error('请先移除代码中重复的素材区')
  const safe=JSON.stringify({files:files.map(({name,b64,mime,kind})=>({name,b64,mime,kind})),stage}).replace(/</g,'\\u003c')
  const player=stage.model?runtime.replace(/<\/script/gi,'<\\/script'):''
  const block=begin+safe+'</script><script>'+bridge+'</script>'+(player?'<script>'+player+'</script>':'')+end
  // Preserve leading charset and CSP declarations in the exported document.
  const match=/<head(?:\s[^>]*)?>/i.exec(html)||/<!doctype[^>]*>/i.exec(html)
  const start=match?match.index+match[0].length:0
  const leading=/^(?:\s|<meta\b(?:[^>"']|"[^"]*"|'[^']*')*>|<!--[\s\S]*?-->)+/i.exec(html.slice(start))
  const i=start+(leading?.[0].length||0)
  return html.slice(0,i)+block+html.slice(i)
}
