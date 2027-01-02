import { reactive } from 'vue'
import { emptyStudio, readAssets, readStudio, restoreAssets, packStudio, loadPlayer } from './assets.js'

const initial = () => ({ready:false, clips:[], bones:0, overlay:false,ghost:false,from:0,to:0, index:0, time:0, duration:0, playing:false})
export function useStudio({draft, frame, refresh, changed, notify}) {
  const project=reactive(emptyStudio())
  const state=reactive({busy:false,error:''})
  const playback=reactive(initial())
  let revision=0
  function resetPlayer(){Object.assign(playback,initial());state.error=''}
  function clear(){
    revision++
    state.busy=false
    Object.assign(project,emptyStudio())
    resetPlayer()
  }
  async function run(task){
    if(state.busy)return
    const id=revision
    state.busy=true;state.error=''
    try{await task(()=>revision===id)}
    catch(e){if(revision===id)state.error=e.message||'无法读取所选素材'}
    finally{if(revision===id)state.busy=false}
  }
  async function open(html,stored){
    const id=++revision
    state.busy=true
    try{
      const next=stored?restoreAssets(html,stored):readStudio(html)
      if(next.stage.model)await loadPlayer()
      if(id!==revision)return
      resetPlayer()
      Object.assign(project,{files:next.files,stage:next.stage})
      return next.html
    }catch(e){
      if(id===revision){state.error=e.message;notify(e.message)}
    }finally{if(id===revision)state.busy=false}
  }
  function pack(){return packStudio(draft.html,project)}
  function commit(){changed();refresh()}
  function add(selected){
    const files=Array.from(selected||[])
    if(!files.length)return
    return run(async current=>{
      const all=await readAssets(files,project.files)
      const model=all.slice(project.files.length).find(f=>f.kind==='glb')
      if(model&&!project.stage.model)await loadPlayer()
      if(!current())return
      project.files=all
      if(model&&!project.stage.model){project.stage.model=model.name;project.stage.clip=0;project.stage.cues={}}
      commit()
    })
  }
  function show(name){
    if(name&&!project.files.some(f=>f.name===name&&f.kind==='glb'))return
    if(Object.keys(project.stage.cues).length&&!confirm('更换或停用模型会清空当前模型的声音对点，继续吗？'))return
    return run(async current=>{
      if(name)await loadPlayer()
      if(!current())return
      Object.assign(project.stage,{model:name,clip:0,cues:{}})
      commit()
    })
  }
  function tagFor(f){
    const attr='data-cc-asset="'+f.name+'"'
    return f.kind==='image'?'<img '+attr+' alt="" style="position:relative;max-width:100%">':'<audio '+attr+' style="position:relative" controls preload="metadata"></audio>'
  }
  function insert(f){
    if(state.busy||f.kind==='glb')return
    const tag=tagFor(f)
    if(draft.html.includes(tag))return notify('已插入，可在 index.html 中调整位置')
    const pos=draft.html.search(/<\/body\s*>/i)
    const index=pos<0?draft.html.length:pos
    draft.html=draft.html.slice(0,index)+tag+'\n'+draft.html.slice(index)
    commit()
    notify('已插入 index.html，可在代码中调整位置')
  }
  function remove(f){
    if(state.busy||!window.confirm('从作品移除「'+f.name+'」？手写的引用需自行修改。'))return
    if(f.kind!=='glb')draft.html=draft.html.replace(tagFor(f),'')
    if(project.stage.model===f.name)Object.assign(project.stage,{model:'',clip:0,cues:{}})
    for(const [k,cue] of Object.entries(project.stage.cues))if(cue.name===f.name)delete project.stage.cues[k]
    project.files=project.files.filter(item=>item.name!==f.name)
    commit()
  }
  function command(op,value){
    if(!project.stage.model)return
    const stage=project.stage
    if(op==='select'){stage.clip=value;playback.from=playback.to=0}
    if(op==='range'){playback.from=value[0];playback.to=value[1]}
    if(op==='ghost')playback.ghost=!!value
    if(op==='cue'){
      if(value)stage.cues[playback.index]=value
      else delete stage.cues[playback.index]
      changed()
    }
    if(['speed','repeat','background'].includes(op))stage[op]=value
    if(['select','speed','repeat','background'].includes(op))changed()
    if(op==='bones')playback.overlay=value
    frame.value?.contentWindow?.postMessage({studioCommand:1,op,value},'*')
  }
  function handle(data){
    if(!project.stage.model||data?.ccStudioV1!==true)return
    if(typeof data.audioHint==='string'){notify(data.audioHint.slice(0,100));return}
    if(typeof data.error==='string'){state.error=data.error.slice(0,150);return}
    if(data.ready===true&&Array.isArray(data.clips)&&data.clips.length<=512){
      playback.clips=data.clips.map((s,i)=>typeof s==='string'?s.slice(0,80):'动作 '+(i+1))
      playback.bones=Number.isSafeInteger(data.bones)?data.bones:0
      playback.ready=true
    }
    if(Number.isInteger(data.index)&&data.index>=0&&data.index<playback.clips.length)playback.index=data.index
    if(Number.isFinite(data.duration)&&data.duration>=0&&data.duration<1e7)playback.duration=data.duration
    if(Number.isFinite(data.time))playback.time=Math.max(0,Math.min(data.time,playback.duration))
    playback.playing=data.playing===true
  }
  return {project,state,playback,open,clear,pack,add,show,insert,remove,command,handle,resetPlayer}
}
