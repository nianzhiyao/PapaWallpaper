import { computed, onMounted, onBeforeUnmount, ref, shallowRef } from 'vue'
import validator from './layout-validator.js'
import frost from './presets/frost-glass.ccwall-layout.json'
import graphite from './presets/obsidian-graphite.ccwall-layout.json'
import spruce from './presets/spruce-editorial.ccwall-layout.json'

import frostV2 from './presets/frost-glass-v2.ccwall-layout.json'
import graphiteV2 from './presets/obsidian-graphite-v2.ccwall-layout.json'
import spruceV2 from './presets/spruce-editorial-v2.ccwall-layout.json'
import {validateGalleryLayout,loadGalleryLayout,prepareGalleryLayout,persistGalleryLayout,STORAGE_KEY,V2_STORAGE_KEY} from './layout-state.js'
export const layoutPresets=Object.freeze([frost,graphite,spruce,frostV2,graphiteV2,spruceV2].map(validateGalleryLayout))
export {validateGalleryLayout,loadGalleryLayout,prepareGalleryLayout,STORAGE_KEY,V2_STORAGE_KEY}
// Ensure a valid document cannot consume the entire work area. Requested fields
// remain intact in storage/export; only runtime placements are conservatively reduced.
export function safeProfile(doc,windowWidth,view='discover',windowHeight=900){
  const original=validator.resolveProfile(doc,windowWidth,view),l=validator.viewLayout(doc,view)
  if(!original||!l)return null
  let p={...original}
  const compact=p.name==='compact'
  const full=doc.version===2
  const tight=full&&(windowHeight<900||windowWidth<1220)
  const pad=full?Math.max(12,Math.min(tight?12:20,l.shell.padding)):Math.min(compact?12:24,l.shell.padding)
  const gap=Math.min(full?(tight?9:16):24,l.shell.gap)
  const available=Math.min(l.shell.maxWidth,windowWidth)-2*pad
  let left=p.nav==='left'?l.navigation.expandedWidth:p.nav==='rail'?l.navigation.railWidth:0
  let right=p.sidebar!=='none'?l.sidebar.width:0
  if(available-left-right-(left?gap:0)-(right?gap:0)<330 && right){
    p.sidebar='none';right=0
    if(p.search==='sidebar')p.search='inline'
  }
  if(available-left-(left?gap:0)<330 && left){
    p.nav='top';left=0
  }
  if(compact||available<850){
    if(p.search==='header')p.search='inline'
    if(available<560)p.nav='bottom'
  }
  // Side tools remain one click away when an actual card plus the controls no longer fit.
  if(full&&right&&available-left-right-gap*(left?2:1)<Math.max(670,2*l.cards.minWidth+l.cards.gap)){
    right=0;p.sidebar='none'
    if(p.search==='sidebar')p.search='inline'
  }
  if(full&&windowWidth>=875&&p.search==='inline')p.search='header'
  if(full&&windowHeight<850)p.heroHeight=Math.min(p.heroHeight,Math.max(174,Math.round(windowHeight*.31)))
  return {...p,pad,gap,left,right}
}
const ratioValue=k=>k==='4:3'?3/4:k==='3:2'?2/3:9/16
export function layoutCardMetrics(doc,profile,kind,width){
  if(!doc||!profile)return null
  const c=doc.layout.cards
  const max=Number.isFinite(width)&&width>0?width:320
  const minimum=doc.version===2&&c.variant==='compact'?Math.max(241,c.minWidth):c.minWidth
  const count=Math.max(1,Math.min(profile.columns,Math.floor((max+c.gap)/(minimum+c.gap))))
  const ratio=kind==='mobile'?16/9:kind==='head'?1:ratioValue(c.ratio)
  const density=doc.layout.density
  const adjust=density==='compact'?-8:density==='spacious'?12:0
  const caption=c.variant==='editorial'?60+adjust:c.variant==='compact'?44+adjust:0
  return Object.freeze({count,ratio,gap:c.gap,caption,variant:c.variant,details:c.showDetails,badges:c.showBadges})
}
export function layoutStyle(doc,profile,metrics){
  if(!doc||!profile)return undefined
  const l=doc.layout
  return {
    '--gl-max':l.shell.maxWidth+'px','--gl-pad':profile.pad+'px','--gl-gap':profile.gap+'px',
    '--gl-left':profile.left+'px','--gl-side':profile.right+'px',
    '--gl-sidebar-width':l.sidebar.width+'px','--gl-hero-height':profile.heroHeight+'px',
    '--gl-search-width':l.search.width+'px','--gl-grid-gap':(metrics?.gap??l.cards.gap)+'px',
    '--gl-card-ratio':String(1/(metrics?.ratio??ratioValue(l.cards.ratio))),
    '--gl-card-caption':(metrics?.caption??0)+'px', ...tokenStyle(doc.tokens)
  }
} 
// Paired colors are a view concern. The imported file and the serialized preset
// always keep their original single, validated palette.
const paired = {
  'spruce-editorial-v2':['#1E211C','#282A22','#2D3028','#393B31','#FFF4DF','#CCC3AA','#525447','#ACCC99','#192A1E','#9CCDA3'],
  'obsidian-graphite-v2':['#E3EAF1','#F2F6FA','#FFFFFF','#ECF1F6','#1B2939','#4C6279','#C3D0DF','#385E84','#FFFFFF','#287464'],
  'frost-glass-v2':['#10202D','#183446','#193446','#24475B','#ECF9FF','#ABCADA','#3E637A','#86D9F8','#082D40','#8BD5C7']
}
const colorKeys=['background','backgroundAlt','surface','surfaceAlt','text','muted','line','accent','accentText','success']
export function displayTokens(doc,scheme){
  const t=doc?.tokens
  if(!t?.colors||t.colorScheme===scheme)return t
  const builtin=layoutPresets.find(x=>x.id===doc.id&&JSON.stringify(x.tokens)===JSON.stringify(t))
  const palette=builtin&&paired[doc.id]
  const values=palette||(scheme==='dark'?paired['frost-glass-v2']:paired['obsidian-graphite-v2'])
  const colors=Object.fromEntries(colorKeys.map((key,i)=>[key,values[i]]))
  if(!palette){
    // Keep a custom hue when legible on every surface of the opposite mode.
    const accent=t.colors.accent
    if(colorKeys.slice(0,4).every(k=>validator.contrast(accent,colors[k])>=3)){
      colors.accent=accent;colors.accentText=t.colors.accentText
    }
  }
  return {...t,colorScheme:scheme,colors}
}
export function tokenStyle(t){
  const f={},c=t?.colors
  if(t&&c){
    const r=t.radius,s=t.surface,accent=c.accent
    Object.assign(f,{
     '--bg':c.background,'--bg-2':c.backgroundAlt,'--panel':c.surface,'--panel-2':c.surfaceAlt,
     '--panel-3':c.surfaceAlt,'--text':c.text,'--sub':c.muted,'--dim':c.muted,'--line':c.line,'--line-2':c.line,
     '--accent':accent,'--accent-2':accent,'--accent-fg':c.accentText,'--accent-soft':accent+'22',
     '--glass':c.surface+Math.round(s.opacity*2.55).toString(16).padStart(2,'0'),
     '--glass-border':c.line,'--skin-btn-bg':accent,'--skin-btn-fg':c.accentText,
     '--radius-panel':r.panel+'px','--radius':r.card+'px','--radius-sm':Math.min(24,r.button)+'px',
     '--gl-panel-radius':r.panel+'px','--gl-card-radius':r.card+'px','--gl-button-radius':r.button+'px',
     '--gl-blur':s.blur+'px','--gl-shadow':s.shadow==='none'?'none':s.shadow==='soft'?'0 10px 24px #213b4013':'0 12px 34px #14232e26',
     '--gl-font-scale':String(t.font.scale/100),'--ok':c.success,
     colorScheme:t.colorScheme
    })
  }
  return f
}
export function dialogBindings(config,family){
  if(!config||!validator.dlgIds.includes(family))return {}
  return {'data-gl-dialog-family':family,'data-gl-dialog-nav':config.navigation,
    'data-gl-dialog-panel':config.panel,'data-gl-dialog-density':config.density,
    'data-gl-dialog-narrow':config.width<=760?'true':undefined,
    style:{'--gl-dialog-width':config.width+'px'}}
}
export function useGalleryLayout(view,creatorSubView=()=> 'library'){
  let initial=null;try{initial=loadGalleryLayout(window.localStorage)}catch{}
  const doc=shallowRef(initial),width=ref(innerWidth),height=ref(innerHeight)
  const selected=computed(()=>doc.value)
  const v2=computed(()=>doc.value?.version===2)
  const active=computed(()=>!!validator.viewLayout(doc.value,view())&&(!v2.value||view()!=='creator'||creatorSubView()==='library'))
  const viewDoc=computed(()=>active.value?{id:doc.value.id,version:doc.value.version,tokens:doc.value.tokens,layout:validator.viewLayout(doc.value,view())}:null)
  const profile=computed(()=>active.value?safeProfile(doc.value,width.value,view(),height.value):null)
  let raf=0
  const resize=()=>{if(!raf)raf=requestAnimationFrame(()=>{raf=0;width.value=innerWidth;height.value=innerHeight})}
  onMounted(()=>window.addEventListener('resize',resize))
  onBeforeUnmount(()=>{window.removeEventListener('resize',resize);if(raf)cancelAnimationFrame(raf)})
  function choose(next){
    doc.value=persistGalleryLayout(window.localStorage,next)
  }
  return {selected,active,profile,width,choose,v2,viewDoc}
}
export { validator }
