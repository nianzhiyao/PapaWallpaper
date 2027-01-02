// Bundled into the author's HTML, never executed in the main WebView.
import {
  ACESFilmicToneMapping, AmbientLight, AnimationMixer, Box3, CanvasTexture,
  DirectionalLight, HemisphereLight, LoadingManager, LoopOnce, LoopRepeat,
  Mesh, MeshBasicMaterial, PerspectiveCamera, PlaneGeometry, Scene,
  SkeletonHelper, Vector3, WebGLRenderer
} from 'three'
import { GLTFLoader } from 'three/addons/loaders/GLTFLoader.js'
import { OrbitControls } from 'three/addons/controls/OrbitControls.js'

const payload = document.getElementById('cc-studio-assets-v1')
const data = payload.ccModelData
delete payload.ccModelData
const config = data.stage
const asset = data.files.find(f => f.name === config.model && f.kind === 'glb')
const parentFrame = window.parent
const send = payload => {
  if (window !== parentFrame) parentFrame.postMessage({ccStudioV1: true, ...payload}, '*')
}
function failure(err) {
  console.error('模型预览', err)
  const label = '无法显示模型，请检查 WebGL 2 支持及模型内的贴图和骨骼'
  send({error: label})
  const text = document.createElement('p')
  text.textContent = label
  text.style.cssText = 'position:fixed;inset:42% 10% auto;text-align:center;background:#172839ee;color:white;padding:18px;border-radius:12px'
  document.body.append(text)
}

let halted = false, fps = 30, wake = () => {}
let muted=window!==parentFrame||!!window.ccwall,volume=.55,voice=null
function stopSound(){if(voice){voice.pause();voice=null}}
function hostState(s) {
  if(typeof s.muted==='boolean')muted=s.muted
  if(Number.isFinite(s.volume))volume=Math.min(1,Math.max(0,s.volume/100))
  if(s.paused||muted||!volume)stopSound()
  if(voice)voice.volume=volume
  if (typeof s.paused === 'boolean') halted = s.paused
  if (Number.isFinite(s.targetFps)) fps = Math.max(10, Math.min(60, s.targetFps))
  wake()
}
window.addEventListener('message', e => {
  if (window !== parentFrame && e.source === parentFrame && e.data?.__ccwallScene && e.data.type === 'state') hostState(e.data)
})

async function mount() {
  if (!asset) return
  window.ccwall?.onState?.(hostState)
  const scene = new Scene()
  const camera = new PerspectiveCamera(34, 1, .01, 1000)
  const renderer = new WebGLRenderer({alpha:true, antialias:true, powerPreference:'low-power'})
  renderer.toneMapping = ACESFilmicToneMapping
  renderer.toneMappingExposure = 1.1
  const canvas = renderer.domElement
  canvas.style.cssText = 'position:fixed;inset:0;display:block;width:100%;height:100%;touch-action:none;cursor:grab'
  canvas.setAttribute('aria-label', asset.name + ' · 拖动旋转，滚轮缩放')
  document.body.prepend(canvas)
  const backgrounds = {
    mist:'radial-gradient(ellipse at 50% 34%,#fafaf3 0%,#e2eee9 47%,#b2d2cf 100%)',
    sand:'radial-gradient(ellipse at 52% 38%,#fff9e8,#f9dfc8 58%,#e9bca4)',
    night:'radial-gradient(ellipse at 46% 26%,#405174,#212d49 55%,#111b2d)',
    clear:'transparent'
  }
  canvas.style.background = backgrounds[config.background] || backgrounds.mist
  const manager = new LoadingManager()
  // Images extracted by GLTFLoader from bufferViews use local object URLs.
  manager.setURLModifier(url => {
    if (!url.startsWith('blob:')) throw Error('此模型含外链资源')
    return url
  })
  let failedImage = false
  manager.onError = () => { failedImage = true }
  const raw = atob(asset.b64)
  const bytes = new Uint8Array(raw.length)
  for (let i=0;i<raw.length;i++) bytes[i] = raw.charCodeAt(i)
  const model = await new GLTFLoader(manager).parseAsync(bytes.buffer, '')
  if (failedImage) throw Error('图片无法解码')
  const root = model.scene
  scene.add(root)
  const box = new Box3().setFromObject(root)
  if (box.isEmpty()) throw Error('场景为空')
  const size = box.getSize(new Vector3()), center = box.getCenter(new Vector3())
  const span = Math.max(size.x,size.y,size.z,.00001)
  const hemi = new HemisphereLight(0xfff9ee,0xb3bfe0,1.67)
  const key = new DirectionalLight(0xffeccd,2.15)
  key.position.set(3,5,4)
  const rim = new DirectionalLight(0xd9edff,1.82)
  rim.position.set(-3,3,-2)
  scene.add(hemi,key,rim,new AmbientLight(0xffffff,.17))
  const pad = document.createElement('canvas')
  pad.width=pad.height=128
  const ctx = pad.getContext('2d')
  const grad = ctx.createRadialGradient(64,64,0,64,64,64)
  grad.addColorStop(0,'rgba(20,28,39,.40)')
  grad.addColorStop(.55,'rgba(20,28,39,.17)')
  grad.addColorStop(1,'rgba(20,28,39,0)')
  ctx.fillStyle=grad;ctx.fillRect(0,0,128,128)
  const shadow = new Mesh(new PlaneGeometry(Math.max(size.x,span*.6)*1.56,Math.max(size.z,span*.46)*1.42),
    new MeshBasicMaterial({map:new CanvasTexture(pad),transparent:true,depthWrite:false}))
  shadow.rotation.x=-Math.PI/2
  shadow.position.set(center.x,box.min.y-.002*span,center.z)
  scene.add(shadow)
  const controls = new OrbitControls(camera,canvas)
  controls.target.copy(center)
  controls.enablePan = false
  controls.minDistance=span*.36
  controls.maxDistance=span*10
  controls.maxPolarAngle=Math.PI*.54
  camera.near=span*.01;camera.far=span*24
  let home=true
  function homeView(){
    const scale = Math.max(size.y*1.22,Math.hypot(size.x,size.z)/camera.aspect,span*.83)
    const offset = new Vector3(.39,.23,1).normalize().multiplyScalar(scale*2.07)
    camera.position.copy(center).add(offset)
    controls.update(); home=true
  }
  function resize(){
    const w=Math.max(1,innerWidth),h=Math.max(1,innerHeight)
    renderer.setPixelRatio(Math.min(devicePixelRatio,2,3840/Math.max(w,h)))
    renderer.setSize(w,h,false)
    camera.aspect=w/h; camera.updateProjectionMatrix()
    if(home)homeView()
    wake()
  }
  controls.addEventListener('start',()=>{home=false;canvas.style.cursor='grabbing'})
  controls.addEventListener('end',()=>canvas.style.cursor='grab')
  controls.addEventListener('change',()=>wake())
  window.addEventListener('resize',resize)
  resize()
  if(window===parentFrame){
    let drag=null
    window.ccwall?.onPointer?.(e=>{
      if(e.event==='up'||e.event==='click'||halted){drag=null;return}
      if(!Number.isFinite(e.x)||!Number.isFinite(e.y))return
      if(e.event==='move'&&drag){
        if(performance.now()-drag.at>1500){drag=null;return}
        home=false
        controls.rotateLeft((e.x-drag.x)*Math.PI*2/innerHeight)
        controls.rotateUp((e.y-drag.y)*Math.PI*2/innerHeight)
      }
      if(e.event==='down'||drag)drag={x:e.x,y:e.y,at:performance.now()}
    })
  }
  const mixer = new AnimationMixer(root)
  const clips=model.animations
  const names=clips.map((a,i)=>a.name||('动作 '+(i+1)))
  const bones = new SkeletonHelper(root)
  bones.visible=false
  if(bones.bones.length)scene.add(bones)
  let index = -1, action = null, playing = true, speed = config.speed, repeat = config.repeat
  let ghost=false, rangeStart=0, rangeEnd=0, first=true
  const tint=new MeshBasicMaterial({transparent:true,opacity:.48,depthWrite:true})
  function render(){
    if(playing||!action||!ghost){renderer.render(scene,camera);return}
    // Draw the neighbours behind the current pose. Reusing its depth buffer
    // would leave patches of the two preview colours across the face.
    renderer.clear()
    const at=action.time,wasPaused=action.paused,lines=bones.visible
    renderer.autoClear=false
    shadow.visible=bones.visible=false
    scene.overrideMaterial=tint
    action.paused=true
    for(const side of [-1,1]){
      const t=at+side/fps
      if(t<0||t>action.getClip().duration)continue
      action.time=t;mixer.update(0)
      renderer.clearDepth()
      tint.color.set(side<0?0x009eab:0xec7851)
      renderer.render(scene,camera)
    }
    action.time=at;mixer.update(0);action.paused=wasPaused
    shadow.visible=true;bones.visible=lines
    scene.overrideMaterial=null;renderer.clearDepth()
    renderer.render(scene,camera);renderer.autoClear=true
  }
  let currentFile='',clipAudio=null
  function triggerCue(prev,now){
    const cue=config.cues[index]
    if(!cue||muted||!volume||document.hidden||halted)return
    const crossed=prev<=now?cue.time>prev&&cue.time<=now:cue.time>prev||cue.time<=now
    if(!crossed||cue.time>action.getClip().duration||rangeEnd&&(cue.time<rangeStart||cue.time>rangeEnd))return
    stopSound()
    if(currentFile!==cue.name){
      const src=window.ccAssets.url(cue.name)
      if(!src)return
      currentFile=cue.name;clipAudio=new Audio(src)
    }
    voice=clipAudio;voice.currentTime=0;voice.volume=volume
    voice.play().catch(err=>{
      if(err.name==='NotAllowedError')send({audioHint:'请先在模型画面内点一下，允许播放声音'})
      else if(err.name!=='AbortError')send({audioHint:'声音无法播放，请检查音频格式'})
    })
  }
  let req = 0, last = 0, lastNotify = 0, nextFrame = 0, disposed = false
  function status(full=false) {
    const meta = full ? {clips:names, bones:bones.bones.length, ready:true} : {}
    send({...meta,index,time:action?.time||0,duration:action?.getClip().duration||0,playing:!!action&&playing})
  }
  function frame(now){
    req=0
    if(halted||document.hidden||disposed){last=0;return}
    const delta=last?Math.min(150,now-last):0
    if(last && playing && action && now+.8<nextFrame){req=requestAnimationFrame(frame);return}
    const interval=1000/fps
    nextFrame=(last&&Math.abs(now-nextFrame)<interval?nextFrame:now)+interval
    last=now
    if(action&&playing){
      const before=first?-1:action.time
      first=false
      const dt=delta*.001*speed
      if(rangeEnd&&action.time+dt>=rangeEnd){
        action.time=rangeStart+(action.time+dt-rangeEnd)%(rangeEnd-rangeStart)
        mixer.update(0)
      }else mixer.update(dt)
      triggerCue(before,action.time)
    }
    render()
    window.ccwall?.__reportFrame?.()
    if (playing&&action) {
      if(now-lastNotify>=85){status();lastNotify=now}
      req=requestAnimationFrame(frame)
    } else last=0
  }
  wake=()=>{if(!disposed&&!req&&!halted&&!document.hidden)req=requestAnimationFrame(frame)}
  function loopMode(){
    if(!action)return
    action.clampWhenFinished=true
    action.setLoop(repeat?LoopRepeat:LoopOnce,repeat?Infinity:1)
  }
  function select(i){
    if(!Number.isInteger(i)||!clips[i])return
    mixer.stopAllAction();stopSound()
    first=true;rangeStart=rangeEnd=0
    index=i
    action=mixer.clipAction(clips[i]).reset().play()
    loopMode();last=0;playing=true
    mixer.update(0)
  }
  mixer.addEventListener('finished',()=>{playing=false;status()})
  function command(v){
    if(!v||typeof v!=='object')return
    if(v.op==='select') select(v.value)
    if(v.op==='ghost')ghost=!!v.value
    if(v.op==='range'&&action&&Array.isArray(v.value)){
      const [a,b]=v.value
      if(a===0&&b===0)rangeStart=rangeEnd=0
      else if(Number.isFinite(a)&&Number.isFinite(b)&&a>=0&&b-a>=.05&&b<=action.getClip().duration){
        rangeStart=a;rangeEnd=b
        action.time=a;action.paused=false;playing=true;last=0;first=true;mixer.update(0)
      }
    }
    if(v.op==='cue'){
      stopSound()
      if(v.value&&Number.isFinite(v.value.time)&&data.files.some(f=>f.kind==='audio'&&f.name===v.value.name))
        config.cues[index]=v.value
      else delete config.cues[index]
    }
    if(v.op==='play'&&action){
      playing=!!v.value;last=0
      if(playing){
        if(action.time>=action.getClip().duration){action.reset().play();first=true}
        if(rangeEnd&&(action.time<rangeStart||action.time>=rangeEnd)){action.time=rangeStart;first=true}
        action.paused=false
      } else stopSound()
    }
    if(v.op==='seek'&&action&&Number.isFinite(v.value)){
      playing=false;last=0;stopSound()
      action.time=Math.min(action.getClip().duration,Math.max(0,v.value))
      action.paused=true;first=action.time===0
      mixer.update(0)
    }
    if(v.op==='speed'&&Number.isFinite(v.value)) speed=Math.max(.1,Math.min(3,v.value))
    if(v.op==='repeat'){repeat=!!v.value;loopMode()}
    if(v.op==='bones')bones.visible=!!v.value
    if(v.op==='background'&&Object.hasOwn(backgrounds,v.value))canvas.style.background=backgrounds[v.value]
    if(v.op==='home')homeView()
    status(v.op==='status');wake()
  }
  addEventListener('message',e=>{
    if(window!==parentFrame&&e.source===parentFrame&&e.data?.studioCommand===1)command(e.data)
  })
  document.addEventListener('visibilitychange',()=>{last=0;if(document.hidden)stopSound();wake()})
  addEventListener('pagehide',e=>{
    if(e.persisted)return
    disposed=true;cancelAnimationFrame(req);controls.dispose();mixer.stopAllAction()
    scene.traverse(o=>{
      o.geometry?.dispose()
      for(const m of [o.material].flat())if(m){
        for(const t of Object.values(m))if(t?.isTexture){t.image?.close?.();t.dispose()}
        m.dispose()
      }
    })
    stopSound();tint.dispose();renderer.dispose()
  },{once:true})
  window.ccModel=Object.freeze({clips:names.slice(),play:i=>{if(i!=null)select(i);command({op:'play',value:true})},
    pause:()=>command({op:'play',value:false}),seek:t=>command({op:'seek',value:t}),resetView:homeView})
  select(clips[config.clip]?config.clip:0)
  status(true);wake()
  window.dispatchEvent(new Event('ccmodelready'))
}
if(document.readyState==='loading')document.addEventListener('DOMContentLoaded',()=>mount().catch(failure),{once:true})
else mount().catch(failure)

