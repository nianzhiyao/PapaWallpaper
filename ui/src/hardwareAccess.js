import { computed, onBeforeUnmount, onMounted, reactive, ref, shallowRef, watch } from 'vue'

// The capability is owned by the trusted host component, never an iframe.
// Only a current, explicitly declared document can receive a matching session.
const finite = v => typeof v === 'number' && Number.isFinite(v)
const empty = (reason='尚未授权', status='revoked') => ({ status, reason, granted:false, targetFps:null, drawFps:null, metrics:null })
const features = value => Array.isArray(value?.features) ? value.features : []
const declared = (value,feature) => features(value).includes(feature)
const hasCapability = value => declared(value,'hardware') || declared(value,'audioSpectrum')
const sceneOrigins=['https://scenes.ccwall.local','https://userscenes.ccwall.local']
const validNonce=v=>typeof v==='string'&&/^[0-9a-f]{48}$/.test(v)
const parsed = text => { try { const x=JSON.parse(String(text||''));return x && typeof x==='object' && !Array.isArray(x)?x:null } catch { return null } }
export function hardwareMetrics(raw) {
  if (!raw || typeof raw !== 'object') return null
  const num=(k,lo=0,hi=Infinity)=>finite(raw[k])&&raw[k]>=lo&&raw[k]<=hi?raw[k]:null
  const flag=k=>typeof raw[k]==='boolean'?raw[k]:null
  return {
    cpuPercent:num('cpuPercent',0,100),gpuPercent:num('gpuPercent',0,100),
    cpuTemperatureC:num('cpuTemperatureC',-70,200),gpuTemperatureC:num('gpuTemperatureC',-70,200),thermalZoneC:num('thermalZoneC',-70,200),
    memoryUsedMiB:num('memoryUsedMiB'),memoryTotalMiB:num('memoryTotalMiB'),
    processTreePrivateMiB:num('processTreePrivateMiB'),processTreeWorkingSetMiB:num('processTreeWorkingSetMiB'),
    processTreePartial:flag('processTreePartial'),gpuPartial:flag('gpuPartial'),available:flag('available'),
    gpuMethod:raw.gpuMethod==='busiest-physical-engine'?raw.gpuMethod:null,
    thermalZoneMethod:['ACPI-thermal-zone','unavailable'].includes(raw.thermalZoneMethod)?raw.thermalZoneMethod:null,
    sampleAgeMs:num('sampleAgeMs')
  }
}
const fps = v => finite(v)&&v>=0&&v<=240?v:null
const token=()=> {
  const bytes=new Uint8Array(24);crypto.getRandomValues(bytes)
  return Array.from(bytes,v=>v.toString(16).padStart(2,'0')).join('')
}
const trusted=e=>e?.isTrusted===true
const monitorId=m=>Number.isInteger(m?.index)?m.index:null
const statusOf=(s,audio=false)=>(audio?['active','starting','paused','revoked','unavailable']:['active','paused','revoked','unavailable']).includes(s)?s:'unavailable'
const audioReasons = {start_failed:'本机频谱采集无法启动，请重新授权',capture_failed:'本机频谱采集已中断，请重新授权',endpoint_changed:'系统播放设备已变化，请重新授权',sample_unavailable:'暂时无法获取频谱，请重新授权',declaration_missing:'作品未声明 audioSpectrum',preview_inactive:'当前预览已失效',invalid_target:'目标播放屏幕已变化'}
const audioReason = v => typeof v==='string'&&Object.hasOwn(audioReasons,v)?audioReasons[v]:'本机未允许或无法读取系统播放频谱'
export function audioSpectrum(raw) {
  const unit = v => finite(v)&&v>=0&&v<=1
  if(!raw||typeof raw!=='object'||!Array.isArray(raw.bins)||raw.bins.length!==128||!Array.from(raw.bins).every(unit)||!['low','mid','high','rms'].every(k=>unit(raw[k])))return null
  return {bins:raw.bins.slice(),low:raw.low,mid:raw.mid,high:raw.high,rms:raw.rms}
}


export function useHardwareAccess(ctx) {
  const {props,emit,subView,selectedScene,wbIframe,codeIframe,codeDraft,codeSourceSceneId,screenIndex,postToFrame}=ctx
  const wbReadyId=ref(''),wbRevision=ref(0),wbKey=ref(0),workbenchSrcdoc=ref(undefined),wbSpec=shallowRef(null),codeReady=ref(false),codeKey=ref(0),codeSpec=shallowRef(null)
  let codePort=null,wbPort=null,wbLastFrame=null,codeLastFrame=null
  const capabilities=[]
  function revokeFor(view,reason){for(const c of capabilities)if(!view||c.session.value?.view===view)c.revokePreview(reason)}
  const visible=()=>props.hardwareHostVisible!==false&&!document.hidden
  const manifest=computed(()=>parsed(codeDraft.manifest))
  const codeMatches=()=>{const q=codeSpec.value;return !!q&&q.id===String(codeDraft.id||'').trim()&&q.html===codeDraft.html&&q.manifest===codeDraft.manifest&&q.name===codeDraft.name}
  const identity=computed(()=>{
    if(!visible())return null
    if(subView.value==='workbench'){
      const sc=selectedScene.value,frame=wbIframe.value
      let origin=''
      if(sc?.previewUrl&&frame?.getAttribute('sandbox')?.includes('allow-same-origin'))try{origin=new URL(sc.previewUrl,location.href).origin}catch{}
      if(sc?.id&&wbReadyId.value===sc.id&&frame?.contentWindow&&(!hasCapability(sc)||!!wbPort)&&(!sc.previewUrl||sceneOrigins.includes(origin)))return { view:'workbench',sceneId:sc.id,features:features(sc),revision:wbRevision.value,frame,window:frame.contentWindow,draft:false,origin,nonce:wbSpec.value?.nonce,port:wbPort }
    }
    if(subView.value==='code'&&codeReady.value&&codeMatches()){
      const sc=codeSpec.value,frame=codeIframe.value
      if(sc.id&&frame?.contentWindow&&codePort)return { view:'code',sceneId:sc.id,features:sc.features,revision:codeKey.value,frame,window:frame.contentWindow,draft:true,nonce:sc.nonce,port:codePort }
    }
    return null
  })
  function prepareWorkbenchDocument(){
    wbReadyId.value='';wbSpec.value=null;wbKey.value++
    if(wbPort){wbPort.close();wbPort=null}
    const sc=selectedScene.value
    workbenchSrcdoc.value=sc?.previewUrl?undefined:sc?.inlineHtml
    if(hasCapability(sc)){
      try{
        const nonce=token()
        if(sc.previewUrl){
          const url=new URL(sc.previewUrl,location.href)
          if(sceneOrigins.includes(url.origin))wbSpec.value={sceneId:sc.id,nonce,origin:url.origin,url:url.href}
        }else if(typeof sc.inlineHtml==='string'){
          wbSpec.value={sceneId:sc.id,nonce,origin:'null',url:'about:srcdoc'}
          workbenchSrcdoc.value=injectHardwarePreview(sc.inlineHtml,nonce)
        }
      }catch{wbSpec.value=null}
    }
  }
  function loadWorkbench(e){
    const frame=e?.currentTarget||wbIframe.value
    if(!frame||frame!==wbIframe.value)return
    revokeFor('workbench','预览已重新载入，请从作品库重新打开再授权')
    const repeated=wbLastFrame===frame;wbLastFrame=frame;wbRevision.value++;wbReadyId.value=''
    if(wbPort){wbPort.close();wbPort=null}
    if(repeated){if(wbSpec.value)wbSpec.value.waiting=false;return}
    const sc=selectedScene.value
    if(wbSpec.value?.sceneId===sc?.id){
      const spec=wbSpec.value;spec.waiting=true
      try {frame.contentWindow.postMessage({__ccwallScene:true,type:'previewHello',nonce:spec.nonce,url:spec.url},spec.origin==='null'?'*':spec.origin)}
      catch {spec.waiting=false}
      return
    }
    if(!hasCapability(sc))wbReadyId.value=sc?.id||''
  }
  function clearCode(){
    revokeFor('code','代码画面已更换，请重新授权')
    codeReady.value=false;if(codePort){codePort.close();codePort=null}codeSpec.value=null;codeKey.value++
  }
  function prepareCodeDocument(html,inject){
    clearCode()
    let nonce='';try{nonce=token()}catch{return inject(html,'',false)}
    codeSpec.value={id:String(codeDraft.id||'').trim(),name:codeDraft.name,html:codeDraft.html,manifest:codeDraft.manifest,features:features(parsed(codeDraft.manifest)),nonce,origin:'null',url:'about:srcdoc'}
    return inject(html,nonce,hasCapability(manifest.value))
  }
  function loadCode(e){
    const frame=e?.currentTarget||codeIframe.value
    if(!frame||frame!==codeIframe.value)return
    revokeFor('code','代码预览已自行重载，请手动热重载后再授权')
    const repeated=codeLastFrame===frame;codeLastFrame=frame
    codeReady.value=false;if(codePort){codePort.close();codePort=null}
    if(repeated){if(codeSpec.value)codeSpec.value.waiting=false;return}
    // The injected per-document responder proves the frame is our current srcdoc.
    // Remote/in-frame navigations that do not contain the current nonce stay unready.
    if(codeSpec.value&&codeMatches()){codeSpec.value.waiting=true;postToFrame(codeIframe,{type:'previewHello',nonce:codeSpec.value.nonce,url:codeSpec.value.url})}
  }
  function onFrameMessage(e){
    // Child creates the port in its own document, then transfers only the
    // host end. Never send a port into a WindowProxy which may have navigated.
    const matchesReady=(spec,frame)=>spec?.waiting&&frame?.contentWindow===e.source&&e.origin===spec.origin&&
      e.data?.__ccwallPreviewReady===spec.nonce&&validNonce(spec.nonce)&&validNonce(e.data?.documentId)&&e.data?.url===spec.url&&e.ports?.length===1
    function connect(spec,isCode){
      const port=e.ports[0],documentId=e.data.documentId;spec.waiting=false
      port.onmessage=ev=>{
        if(ev.data?.documentId!==documentId)return
        if(ev.data?.frameReport===1&&ev.data.nonce===spec.nonce){
          for(const c of capabilities)c.onPortReport(port,ev.data)
          return
        }
        if(ev.data?.documentEnded!==spec.nonce)return
        if(isCode&&codePort===port&&codeSpec.value===spec){
          revokeFor('code','当前代码文档已离开，请重新热重载授权');codeReady.value=false;codePort=null;port.close()
        }else if(!isCode&&wbPort===port&&wbSpec.value===spec){
          revokeFor('workbench','当前试玩文档已离开，请从作品库重新打开');wbReadyId.value='';wbPort=null;port.close()
        }
      }
      port.start()
      if(isCode){codePort=port;codeReady.value=true}
      else {wbPort=port;wbReadyId.value=spec.sceneId}
    }
    if(subView.value==='code'&&codeMatches()&&!codePort&&matchesReady(codeSpec.value,codeIframe.value))connect(codeSpec.value,true)
    else if(subView.value==='workbench'&&!wbPort&&wbSpec.value?.sceneId===selectedScene.value?.id&&matchesReady(wbSpec.value,wbIframe.value))connect(wbSpec.value,false)
    else if(e.data?.__ccwallPreviewReady&&e.ports?.length){for(const p of e.ports)p.close()}
    for(const c of capabilities)c.onFrameMessage(e)
  }

  const doc={identity,visible,manifest,codeMatches,codeReady}
  const hw=useCapabilityAccess(ctx,doc,'hardware'), audio=useCapabilityAccess(ctx,doc,'audioSpectrum')
  capabilities.push(hw,audio)
  // Flush synchronously before Vue removes/reuses a frame, not on the next tick.
  watch(subView,(v,old)=>{if(v!==old){revokeFor(null,'已切换工作区');wbReadyId.value='';if(v==='workbench')prepareWorkbenchDocument();else if(wbPort){wbPort.close();wbPort=null}if(v!=='code')codeReady.value=false;for(const c of capabilities)c.desktopReason.value=''}},{flush:'sync'})
  watch([()=>selectedScene.value?.id,()=>selectedScene.value?.previewUrl,()=>selectedScene.value?.inlineHtml,()=>JSON.stringify(features(selectedScene.value))],()=>{
    revokeFor('workbench','作品或清单已变化，请重新授权')
    prepareWorkbenchDocument();for(const c of capabilities)c.desktopReason.value=''
  },{flush:'sync',immediate:true})
  watch(()=>[codeDraft.id,codeDraft.name,codeDraft.html,codeDraft.manifest,codeSourceSceneId.value],()=>{
    if(subView.value==='code'){codeReady.value=false;revokeFor('code','代码已编辑，热重载后可重新授权')}
  },{flush:'sync'})
  watch(()=>props.hardwareHostVisible,v=>{if(v===false)revokeFor(null,'宿主窗口隐藏，已撤回试听授权')},{flush:'sync'})
  function visibility(){if(document.hidden)revokeFor(null,'窗口隐藏，已撤回试听授权')}
  onMounted(()=>{
    document.addEventListener('visibilitychange',visibility)
    for(const c of capabilities)c.query()
  })
  onBeforeUnmount(()=>{
    revokeFor(null,'已离开工坊');if(codePort){codePort.close();codePort=null}if(wbPort){wbPort.close();wbPort=null}for(const c of capabilities)c.dispose();document.removeEventListener('visibilitychange',visibility)
  })

  return reactive({...hw.publicAPI,audio:audio.publicAPI,codeKey,wbKey,workbenchSrcdoc,
    loadWorkbench,clearCode,prepareCodeDocument,loadCode,onFrameMessage})
}

function useCapabilityAccess(ctx,doc,feature) {
  const {props,emit,subView,selectedScene,screenIndex}=ctx
  const {identity,visible,manifest,codeMatches,codeReady}=doc
  const audio=feature==='audioSpectrum',cmd=audio?'audio_access':'hardware_access',event=audio?'audio-access':'hardware-access',label=audio?'音频频谱':'硬件'
  const reset=(reason='尚未授权',status='revoked')=>({...empty(reason,status),...(audio?{spectrum:null}:{})})
  const preview=ref(reset()),session=shallowRef(null),lastReport=ref(0)
  let grantTimer=0,staleTimer=0,lastSample=0,desktopTimer=0,lastSequence=-1,audioDesktopTimer=0
  const audioDesktopFresh=ref(false)
  const desktopPending=shallowRef(null),desktopReason=ref(''),desktopSuppressed=ref(new Set())
  const state=()=>audio?props.audioState:props.hardwareState
  const desktopKey=(scene,device)=>JSON.stringify([scene,device])
  function suppressDesktop(scene,targets){desktopSuppressed.value=new Set([...desktopSuppressed.value,...targets.map(t=>desktopKey(scene,t.device))])}
  const previewDeclared=computed(()=>subView.value==='workbench'?declared(selectedScene.value,feature):subView.value==='code'?declared(manifest.value,feature):false)
  const previewReady=computed(()=>!!identity.value?.features.includes(feature))
  const previewNotice=computed(()=>{
    if(!previewDeclared.value)return '当前 scene.json 的 features 未声明 '+feature+'。不读取数据，也不启动采样。'
    if(!visible())return '宿主已隐藏，试听授权已停止。返回窗口后可手动重新授权。'
    if(subView.value==='code'&&(!codeMatches()||!codeReady.value))return '请先热重载并等待当前代码加载，之后才能授权；编辑区与运行中的文档必须一致。'
    if(!identity.value)return subView.value==='workbench'&&selectedScene.value?.previewUrl?'等待当前文档的安全桥接。若仍不可用，请从作品库重新打开，或用代码工坊热重载试玩；未完成桥接不会授权。':'等待当前试玩画面加载。'
    return audio?'仅在当前作品本次预览读取系统正在播放的声音的匿名频谱。宿主不录音、不读取歌名、不外传、不改变音量；作品脚本可读取频谱，只授权信任的作品。编辑、重载、切换、离开或隐藏即撤回。':'仅在本次当前作品预览内授权；切换作品、编辑、重载、离开或隐藏窗口即撤回。作品脚本将能够读取以下本机指标，请只授权信任的作品。'
  })
  const matches=s=>{
    const a=identity.value
    return !!s&&!!a&&a.features.includes(feature)&&a.window===s.window&&a.frame===s.frame&&a.sceneId===s.sceneId&&a.view===s.view&&a.revision===s.revision
  }
  function blankTo(s,status='revoked'){
    if(!s?.frame || s.frame.contentWindow!==s.window)return
    sendPacket(s,audio?{type:feature,scope:'preview',status,monitor:null,spectrum:null,__audioSequence:Math.max(0,lastSequence)}:{type:'hardware',scope:'preview',status,monitor:null,targetFps:null,drawFps:null,metrics:null})
  }
  function sendPacket(s,m){
    // No WindowProxy fallback: a navigated same-origin page must not receive
    // a sample while its load event is still pending. Ports are document-bound.
    try{s.port?.postMessage({__ccwallScene:true,...m})}catch{}
  }
  function deliver(){
    const s=session.value;if(!matches(s))return
    const d=preview.value,active=d.granted&&d.status==='active'
    if(audio){sendPacket(s,{type:feature,scope:'preview',status:d.status==='pending'?'revoked':d.status,monitor:null,spectrum:active&&d.spectrum?audioSpectrum(d.spectrum):null,__audioSequence:Math.max(0,lastSequence)});return}
    sendPacket(s,{type:'hardware',scope:'preview',status:d.status==='pending'?'revoked':d.status,monitor:null,
      targetFps:active?d.targetFps:null,drawFps:active?d.drawFps:null,metrics:active&&d.metrics?{...d.metrics}:null})
  }
  function stopTimers(){clearTimeout(grantTimer);clearInterval(staleTimer);grantTimer=staleTimer=0;lastReport.value=0;lastSample=0}
  function revokePreview(reason='已撤回本次预览授权',send=true,status='revoked'){
    const s=session.value
    session.value=null;stopTimers();preview.value=reset(reason,status)
    if(s){blankTo(s,status);if(send)emit(event,{cmd,scope:'preview',action:'revoke',sceneId:s.sceneId,token:s.token})}
  }
  function grantPreview(e){
    if(!trusted(e)||!visible())return
    const a=identity.value;if(!a?.features.includes(feature)||session.value||(preview.value.status==='pending'))return
    let key;try{key=token()}catch{preview.value=reset('无法创建安全的本次会话标识','unavailable');return}
    const s={...a,token:key};session.value=s;preview.value={...reset('等待本机宿主确认授权','pending')}
    lastReport.value=0;lastSample=performance.now()
    grantTimer=setTimeout(()=>{if(session.value===s)revokePreview('宿主未返回授权结果；本次未启动采样',true,'unavailable')},5000)
    staleTimer=setInterval(()=>{
      if(!matches(session.value)){revokePreview('当前画面已经变更');return}
      const d=preview.value,now=performance.now();let changed=false
      if(audio&&d.granted&&d.status!=='paused'&&now-lastSample>4300){revokePreview('本机频谱已中断，请重新授权',true,'unavailable');return}
      if(!audio&&d.drawFps!==null&&now-lastReport.value>3000){preview.value={...d,drawFps:null};changed=true}
      if(!audio&&d.granted&&d.status==='active'&&d.metrics&&now-lastSample>4300){
        preview.value={...preview.value,metrics:null,drawFps:null,reason:'暂未收到新的本机采样'};changed=true
      }
      if(changed)deliver()
    },800)
    emit(event,{cmd,scope:'preview',action:'grant',sceneId:a.sceneId,token:key,declared:true,draft:a.draft})
  }
  function denyPreview(e){if(trusted(e))revokePreview('你已拒绝本次预览访问；没有启动'+label+'采样')}
  function userRevokePreview(e){if(trusted(e))revokePreview()}
  function acceptFrameReport(s,r){
    if(!matches(s))return
    const {frames,elapsedMs}=r
    if(!Number.isInteger(frames)||frames<1||frames>800||!finite(elapsedMs)||elapsedMs<400||elapsedMs>5000)return
    const draw=fps(frames*1000/elapsedMs),d=preview.value
    if(draw===null||!d.granted||d.status!=='active')return
    lastReport.value=performance.now()
    preview.value={...d,drawFps:Math.round(draw*10)/10};deliver()
  }
  function onPortReport(port,r){
    if(audio)return
    const s=session.value
    if(s?.port!==port||s.nonce!==r.nonce)return
    acceptFrameReport(s,r)
  }
  function onFrameMessage(e){
    if(audio)return
    const s=session.value
    // Saved URL must report through the same current-document port. Legacy
    // opaque srcdoc reports keep their existing current-frame nonce boundary.
    if(!matches(s)||e.source!==s.window||s.origin||e.data?.__ccwallFrameReport!==1)return
    if(s.nonce&&e.data.nonce!==s.nonce)return
    acceptFrameReport(s,e.data)
  }
  function onSnapshot(raw){
    if(audio&&Number.isSafeInteger(raw?.sequence)){
      lastSequence=raw.sequence
      clearTimeout(audioDesktopTimer);audioDesktopFresh.value=true
      audioDesktopTimer=setTimeout(()=>{audioDesktopFresh.value=false},4300)
    }
    const s=session.value,r=raw?.preview
    if(s&&r&&r.sceneId===s.sceneId&&r.token===s.token){
      if(!matches(s)){revokePreview('当前预览已失效');return}
      clearTimeout(grantTimer);grantTimer=0;lastSample=performance.now()
      const status=statusOf(r.status,audio)
      if(r.granted!==true||status==='revoked'||(audio&&status==='unavailable')){
        // A denial/revocation is terminal for this token; late packets cannot reopen it.
        const reason=audio?audioReason(r.reason):String(r.reason||'本机未允许此作品读取硬件信息')
        const terminal=audio&&status!=='revoked'?'unavailable':status
        session.value=null;stopTimers();preview.value=reset(reason,terminal);blankTo(s,terminal)
        if(audio&&r.granted===true&&terminal==='unavailable')emit(event,{cmd,scope:'preview',action:'revoke',sceneId:s.sceneId,token:s.token})
      }else{
        const old=preview.value
        if(audio){
          const spectrum=status==='active'?audioSpectrum(r.spectrum):null
          const cleanStatus=status==='active'&&!spectrum?'starting':status
          preview.value={...reset('',cleanStatus),granted:true,reason:r.reason?audioReason(r.reason):'',spectrum}
        }
        else preview.value={status,granted:true,reason:String(r.reason||(status==='unavailable'?'暂未收到本机采样；授权仍有效，可随时撤回':'')),targetFps:status==='active'?fps(r.targetFps):null,
          drawFps:status==='active'&&old.status==='active'?old.drawFps:null,metrics:status==='active'?hardwareMetrics(r.metrics):null}
        if(status!=='active')lastReport.value=0
        deliver()
      }
    }else if(s&&r===null&&preview.value.granted){
      // Native may clear its single preview authorization on sleep/host reset.
      revokePreview('本机已停止此预览授权',false)
    }
    const pend=desktopPending.value;if(!pend)return
    const rows=Array.isArray(raw?.desktop)?raw.desktop:[]
    const tagged=raw?.request
    const taggedMatch=tagged?.scope==='desktop'&&tagged.sceneId===pend.sceneId
    const reason=(taggedMatch&&tagged?.reason)||(!tagged&&raw?.reason)||''
    const matched=pend.targets.every(t=>{
      const row=rows.find(x=>x.sceneId===pend.sceneId&&x.monitor===t.monitor&&(audio?x.device===t.device:!x.device||x.device===t.device))
      return pend.action==='grant'?row?.granted===true:!row?.granted
    })
    if(matched||reason){
      if(matched&&pend.action==='grant'){
        const remaining=new Set(desktopSuppressed.value);for(const t of pend.targets)remaining.delete(desktopKey(pend.sceneId,t.device));desktopSuppressed.value=remaining
      }
      clearTimeout(desktopTimer);desktopTimer=0;desktopPending.value=null;desktopReason.value=reason&&audio?audioReason(reason):String(reason||(pend.action==='grant'?'所选屏幕已授权':'所选屏幕已撤回'))
    }
  }
  // Desktop scope is computed only from native engine slots and stable monitor
  // device strings; a single activeSceneId does not prove every monitor matches.
  const desktopTargets=computed(()=>{
    const m=(props.monitors||[]).filter(x=>monitorId(x)!==null&&typeof x.device==='string'&&x.device)
    return (screenIndex.value>=0?m.filter(x=>x.index===screenIndex.value):m).map(x=>({monitor:x.index,device:x.device,name:x.name||'',primary:!!x.primary}))
  })
  const desktopScope=computed(()=>screenIndex.value>=0?`屏幕 ${screenIndex.value+1}`:`全部屏幕（${desktopTargets.value.length} 台）`)
  const desktopDeclared=computed(()=>subView.value==='workbench'&&declared(selectedScene.value,feature))
  const desktopCanGrant=computed(()=>desktopDeclared.value&&desktopTargets.value.length>0&&(screenIndex.value>=0||desktopTargets.value.length===(props.monitors||[]).length)&&desktopTargets.value.every(t=>
    (props.engineSlots||[]).some(s=>s.monitor===t.monitor&&s.mode==='scene'&&s.sceneId===selectedScene.value?.id)))
  const desktopRows=computed(()=>{
    if(subView.value!=='workbench')return []
    const sceneId=selectedScene.value?.id,rows=Array.isArray(state()?.desktop)?state().desktop:[]
    return desktopTargets.value.map(t=>{
      const applied=(props.engineSlots||[]).some(s=>s.monitor===t.monitor&&s.mode==='scene'&&s.sceneId===sceneId)
      const row=rows.find(s=>s.sceneId===sceneId&&s.monitor===t.monitor&&(audio?s.device===t.device:!s.device||s.device===t.device))
      const granted=row?.granted===true,suppressed=desktopSuppressed.value.has(desktopKey(sceneId,t.device)),active=applied&&granted&&!suppressed&&row.status==='active'&&(!audio||audioDesktopFresh.value)
      return {...t,applied,granted,status:suppressed?'revoked':audio&&granted&&row?.status==='active'&&!audioDesktopFresh.value?'unavailable':row?statusOf(row.status,audio):'revoked',reason:String(audio&&granted&&row?.status==='active'&&!audioDesktopFresh.value&&!suppressed?'本机频谱已中断，请重新授权':suppressed&&granted?'已在本地关闭显示，等待宿主撤回确认':(row?.reason?(audio?audioReason(row.reason):row.reason):'')||(!applied?'尚未在此屏应用该作品':'')),
        targetFps:!audio&&active?fps(row.targetFps):null,drawFps:!audio&&active?fps(row.drawFps):null,metrics:!audio&&active?hardwareMetrics(row.metrics):null,...(audio?{spectrum:active?audioSpectrum(row.spectrum):null}:{})}
    })
  })
  const globalCount=computed(()=>Array.isArray(state()?.desktop)?state().desktop.filter(x=>x?.granted===true).length:0)
  const desktopCanRevoke=computed(()=>desktopRows.value.some(r=>r.granted))
  function desktopCommand(action,e){
    if(!trusted(e)||desktopPending.value)return
    const sceneId=selectedScene.value?.id,targets=desktopTargets.value.map(({monitor,device})=>({monitor,device}))
    if(!sceneId||subView.value!=='workbench'||!targets.length)return
    if(action==='grant'&&(!desktopCanGrant.value||!desktopDeclared.value))return
    if(action==='revoke'&&!desktopCanRevoke.value)return
    if(action==='revoke')suppressDesktop(sceneId,targets)
    desktopReason.value='';const monitor=screenIndex.value,s={sceneId,action,targets};desktopPending.value=s
    desktopTimer=setTimeout(()=>{if(desktopPending.value===s){desktopPending.value=null;desktopReason.value='宿主未确认此操作，请刷新授权状态'}},5000)
    emit(event,{cmd,scope:'desktop',action,sceneId,monitor,
      ...(audio&&action==='grant'?{declared:true,draft:false}:{}),...(monitor<0?{targets}:{device:targets[0].device})})
  }
  function denyDesktop(e){if(trusted(e))desktopReason.value='你已拒绝所选桌面访问；没有启动新的本机采样'}
  function revokeAll(e){
    if(!trusted(e))return
    revokePreview('已撤回本次全部访问',false);
    for(const row of state()?.desktop||[]){const device=row.device||(props.monitors||[]).find(m=>m.index===row.monitor)?.device;if(row.granted&&device)suppressDesktop(row.sceneId,[{device}])}
    clearTimeout(desktopTimer);desktopPending.value=null;desktopReason.value='正在撤回全部桌面授权'
    emit(event,{cmd,action:'revoke_all'})
  }

  watch(state,onSnapshot,{flush:'sync'})
  watch(screenIndex,()=>{desktopReason.value='';clearTimeout(desktopTimer);desktopPending.value=null})
  const query=()=>emit(event,{cmd,action:'query'})
  const dispose=()=>{clearTimeout(desktopTimer);clearTimeout(audioDesktopTimer)}
  return {session,revokePreview,onFrameMessage,onPortReport,desktopReason,query,dispose,publicAPI:{
    preview,previewDeclared,previewReady,previewNotice,grantPreview,denyPreview,userRevokePreview,
    desktopDeclared,desktopCanGrant,desktopRows,desktopScope,desktopCanRevoke,desktopPending,desktopReason,
    grantDesktop:e=>desktopCommand('grant',e),revokeDesktop:e=>desktopCommand('revoke',e),denyDesktop,globalCount,revokeAll}}
}

// The actual frame reports explicitly completed draws. This helper does not
// wrap requestAnimationFrame or infer FPS. Each srcdoc has a fresh nonce.
export function injectHardwarePreview(rawHtml,nonce,enableSdk=true) {
  const safeNonce=JSON.stringify(String(nonce||''))
  const bridge=`<script>(function(){
    const nonce=${safeNonce}, enableSdk=${enableSdk?'true':'false'};
    const random=new Uint8Array(24);crypto.getRandomValues(random);const documentId=Array.from(random,x=>x.toString(16).padStart(2,'0')).join('');let bound=false;
    const send=(x)=>{try{parent.postMessage(x,'*')}catch(_){}};
    window.addEventListener('error',e=>send({__ccwallCodeErr:(e.message||'脚本错误')+(e.lineno?' (第 '+e.lineno+' 行)':'')}));
    window.addEventListener('unhandledrejection',e=>send({__ccwallCodeErr:'Promise 异常: '+(e.reason&&e.reason.message?e.reason.message:String(e.reason))}));
    const L={props:[],env:[],state:[],pointer:[],hardware:[],audioSpectrum:[]};
    const S={props:{},env:{},state:{paused:false,muted:true,volume:0,targetFps:30},hardware:{type:'hardware',scope:'preview',monitor:null,status:'revoked',metrics:null,targetFps:null,drawFps:null},audioSpectrum:{type:'audioSpectrum',scope:'preview',monitor:null,status:'revoked',spectrum:null}};
    let since=performance.now(),n=0,audioSequence=-1;
    function resetReport(){since=performance.now();n=0}
    function report(){if(S.hardware.status!=='active'||S.state.paused||document.hidden){resetReport();return}const now=performance.now();if(now-since>5000){since=now;n=0}n++;if(now-since>=850){send({__ccwallFrameReport:1,nonce,frames:n,elapsedMs:now-since});since=now;n=0}}
    function cleanHardware(m){
      const status=['active','paused','revoked','unavailable'].includes(m?.status)?m.status:'unavailable',active=status==='active',r=active&&m.metrics&&typeof m.metrics==='object'?m.metrics:null;
      const num=v=>typeof v==='number'&&Number.isFinite(v)?v:null,flag=v=>typeof v==='boolean'?v:null;
      const metrics=r?{cpuPercent:num(r.cpuPercent),gpuPercent:num(r.gpuPercent),cpuTemperatureC:num(r.cpuTemperatureC),gpuTemperatureC:num(r.gpuTemperatureC),thermalZoneC:num(r.thermalZoneC),memoryUsedMiB:num(r.memoryUsedMiB),memoryTotalMiB:num(r.memoryTotalMiB),processTreePrivateMiB:num(r.processTreePrivateMiB),processTreeWorkingSetMiB:num(r.processTreeWorkingSetMiB),processTreePartial:flag(r.processTreePartial),gpuPartial:flag(r.gpuPartial),available:flag(r.available),gpuMethod:r.gpuMethod==='busiest-physical-engine'?r.gpuMethod:null,thermalZoneMethod:['ACPI-thermal-zone','unavailable'].includes(r.thermalZoneMethod)?r.thermalZoneMethod:null,sampleAgeMs:num(r.sampleAgeMs)}:null;
      return {type:'hardware',scope:'preview',monitor:null,status,targetFps:active?num(m.targetFps):null,drawFps:active?num(m.drawFps):null,metrics}
    }
    const copyHardware=()=>({...S.hardware,metrics:S.hardware.metrics?{...S.hardware.metrics}:null});
    function cleanAudio(m){
      const status=['active','starting','paused','revoked','unavailable'].includes(m?.status)?m.status:'unavailable';
      const r=status==='active'?m.spectrum:null,unit=v=>typeof v==='number'&&Number.isFinite(v)&&v>=0&&v<=1;
      const valid=r&&Array.isArray(r.bins)&&r.bins.length===128&&Array.from(r.bins).every(unit)&&['low','mid','high','rms'].every(k=>unit(r[k]));
      return {type:'audioSpectrum',scope:'preview',status,monitor:null,spectrum:valid?{bins:r.bins.slice(),low:r.low,mid:r.mid,high:r.high,rms:r.rms}:null}
    }
    const copyAudio=()=>({...S.audioSpectrum,spectrum:S.audioSpectrum.spectrum?{...S.audioSpectrum.spectrum,bins:S.audioSpectrum.spectrum.bins.slice()}:null});
    const subscribe=(k,fn)=>{if(typeof fn!=='function')return;L[k].push(fn);if(k==='state'||k==='hardware'||k==='audioSpectrum')try{fn(k==='hardware'?copyHardware():k==='audioSpectrum'?copyAudio():{...S[k]})}catch(_){}else if((k==='props'||k==='env')&&Object.keys(S[k]).length)try{fn(S[k])}catch(_){}};
    const installed=enableSdk&&(!window.ccwall||!window.ccwall.__v1);
    if(installed)window.ccwall={__v1:true,onProps:f=>subscribe('props',f),onEnv:f=>subscribe('env',f),onState:f=>subscribe('state',f),onPointer:f=>subscribe('pointer',f),onHardware:f=>subscribe('hardware',f),onAudioSpectrum:f=>subscribe('audioSpectrum',f),getState:()=>({props:{...S.props},env:{...S.env},state:{...S.state},hardware:copyHardware(),audioSpectrum:copyAudio()}),__reportFrame:report};
    if(installed){for(const [ev,kind] of [['pointerdown','down'],['pointermove','move'],['pointerup','up']])document.addEventListener(ev,e=>{
      if(!e.isTrusted||!L.pointer.length)return;const v={type:'pointer',event:kind,x:e.clientX,y:e.clientY,nx:e.clientX/Math.max(1,innerWidth),ny:e.clientY/Math.max(1,innerHeight),button:e.button};
      for(const fn of L.pointer)try{fn(v)}catch(_){}
    })}
    window.addEventListener('message',e=>{
      if(e.source!==parent||!e.data?.__ccwallScene)return;
      const m=e.data,k=m.type;
      if(k==='previewHello'){
        if(m.nonce!==nonce||m.url!==location.href||bound||document.readyState!=='complete')return;
        bound=true;const channel=new MessageChannel(),port=channel.port1;
        port.onmessage=ev=>{const v=ev.data;if(v?.__ccwallScene&&(v.type==='hardware'||v.type==='audioSpectrum'))window.dispatchEvent(new MessageEvent('message',{data:v,source:parent,origin:e.origin}))};
        try{parent.postMessage({__ccwallPreviewReady:nonce,documentId,url:location.href},e.origin,[channel.port2])}catch(_){port.close();return}
        addEventListener('pagehide',()=>{
          for(const v of [{type:'hardware',metrics:null,targetFps:null,drawFps:null},{type:'audioSpectrum',spectrum:null,__audioSequence:Math.max(0,audioSequence)}])window.dispatchEvent(new MessageEvent('message',{data:{__ccwallScene:true,scope:'preview',status:'revoked',monitor:null,...v},source:parent,origin:e.origin}));
          try{port.postMessage({documentEnded:nonce,documentId})}catch(_){}port.close()
        },{once:true});
        return;
      }
      if(!L[k])return;
      if(k==='audioSpectrum'){
        if(m.scope!=='preview')return;
        const sequence=m.__audioSequence;
        if(!Number.isSafeInteger(sequence)||sequence<0||sequence<audioSequence||(sequence===audioSequence&&m.status==='active'))return;
        audioSequence=sequence;S.audioSpectrum=cleanAudio(m);
        for(const fn of L.audioSpectrum)try{fn(copyAudio())}catch(_){}
        return;
      }
      const v=k==='props'?m.props||{}:m;
      if(k==='props'||k==='env'||k==='state')S[k]={...S[k],...v};else if(k==='hardware'){const previous=S.hardware.status;S.hardware=cleanHardware(v);if(S.hardware.status!=='active'||previous!=='active')resetReport()}
      for(const fn of L[k])try{fn(k==='hardware'?copyHardware():v)}catch(_){}
    });
  })();<\/script>`;
  const s=String(rawHtml||'')
  return /<head[^>]*>/i.test(s)?s.replace(/<head[^>]*>/i,m=>m+bridge):bridge+s
}
