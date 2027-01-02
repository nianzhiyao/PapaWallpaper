<script setup>
import StudioAssets from '../studio/StudioAssets.vue'
import StudioTimeline from '../studio/StudioTimeline.vue'
import { useStudio } from '../studio/useStudio.js'
import SceneControls from './SceneControls.vue'
import HardwareAccessPanel from './HardwareAccessPanel.vue'
import AudioAccessPanel from './AudioAccessPanel.vue'
import { useHardwareAccess, injectHardwarePreview } from '../hardwareAccess.js'
import { computed, nextTick, onBeforeUnmount, onMounted, reactive, ref, watch } from 'vue'
import {
  ArrowBackOutline, CheckmarkOutline, ChevronDownOutline, CloudDownloadOutline, CodeSlashOutline, DownloadOutline,
  ExpandOutline, FolderOpenOutline, LinkOutline, PlayOutline, RefreshOutline,
  SaveOutline, SearchOutline, SparklesOutline, SpeedometerOutline, SunnyOutline, TrashOutline, VolumeHighOutline, VolumeMuteOutline, WaterOutline
} from '@vicons/ionicons5'
import { fileUrl, friendlyMediaTitle, thumbSrc } from '../media.js'

const FLAGSHIP_IDS = new Set(['koi-pond', 'attic-white-cat', 'zen-pavilion', 'bakery-orange-cat'])

const props = defineProps({
  layoutConfig: { type: Object, default: null },
  scenes: { type: Array, default: () => [] },
  activeSceneId: { type: String, default: '' },
  focusSceneId: { type: String, default: '' },
  weather: { type: Object, default: () => ({ city: '北京', kind: 'clear', desc: '晴朗', temp: 22, wind: 6 }) },
  sceneInteractive: { type: Boolean, default: true },
  sceneFps: { type: Number, default: 30 },
  appVolume: { type: Number, default: 0 },
  appMuted: { type: Boolean, default: true },
  pickedMedia: { type: Object, default: null },
  importedForEdit: Object,
  sceneCode: { type: Object, default: null },
  importConflict: { type: Object, default: null },
  library: { type: Array, default: () => [] },
  monitors: { type: Array, default: () => [] },
  engineSlots: { type: Array, default: () => [] },
  hardwareState: { type: Object, default: () => ({ preview: null, desktop: [], samplerActive: false }) },
  audioState: { type: Object, default: () => ({ preview: null, desktop: [], samplerActive: false }) },
  hardwareHostVisible: { type: Boolean, default: true }
})

const emit = defineEmits([
  'apply-scene', 'update-props', 'save-scene', 'import-scene', 'import-scene-url', 'resolve-import-conflict', 'export-scene',
  'delete-scene', 'open-dir', 'read-code', 'pick-media', 'preview-media',
  'desktop-sound', 'toggle-interactive', 'set-scene-fps', 'sim-env', 'refresh-scenes', 'toast', 'clear-focus', 'exit-creator', 'subview-change', 'hardware-access', 'audio-access'
])

// The trusted v2 host supplies only fixed layout choices. Classic/v1 pass null.
const creatorLayout = computed(() => {
  const l=props.layoutConfig
  if(!l)return null
  const one=(v,a,d)=>a.includes(v)?v:d
  const range=(v,lo,hi,d)=>Number.isInteger(v)?Math.min(hi,Math.max(lo,v)):d
  return {preview:one(l.preview,['left','right','stacked'],'left'),inspectorWidth:range(l.inspectorWidth,280,460,360),
    toolbar:one(l.toolbar,['top','bottom'],'top'),density:one(l.density,['compact','comfortable','spacious'],'comfortable'),
    libraryColumns:range(l.libraryColumns,2,5,3),libraryCards:one(l.libraryCards,['grid','list'],'grid'),search:one(l.search,['header','inline'],'inline')}
})
const creatorLayoutStyle = computed(()=>creatorLayout.value?{
  '--gl-creator-inspector':creatorLayout.value.inspectorWidth+'px',
  '--gl-creator-columns':creatorLayout.value.libraryColumns
}:undefined)
const libraryQuery=ref('')
const visibleScenes=computed(()=>{
  const q=creatorLayout.value?libraryQuery.value.trim().toLocaleLowerCase():''
  if(!q)return props.scenes
  return props.scenes.filter(s=>[s.name,s.description,s.author,s.id,...(Array.isArray(s.tags)?s.tags:[])]
    .some(v=>typeof v==='string'&&v.toLocaleLowerCase().includes(q)))
})
const subView = ref('library') // library | workbench | visual | code
const libraryScroll = ref(null)
let libraryScrollTop = 0
const sceneUrlOpen = ref(false)
const sceneUrlInput = ref('')
const previewAspect = ref('fill') // 'fill' | '16:9' | 'native'
const stageExpanded = ref(false)  // narrow window full-width preview toggle
const wbLoaded = ref(false)       // Item 37: cover poster fade-in eliminates black flash on scene switch
const previewMuted = ref(!!props.appMuted)
const simSyncDesktop = ref(false) // Item 34: default preview-only, explicit sync to desktop!
const simScope = ref('scene')     // Item 31: 'scene' (仅本场景临时) | 'studio' (整个工坊)
const conflictNewId = ref('')
watch(() => props.importConflict, (c) => {
  if (c && c.suggestedId) conflictNewId.value = c.suggestedId
}, { immediate: true })
watch(() => props.appMuted, (m) => {
  previewMuted.value = !!m
  pushPreviewMuteState()
})
function pushPreviewMuteState() {
  const st = { type: 'state', paused: false, muted: !!previewMuted.value, volume: previewMuted.value ? 0 : 45, targetFps: props.sceneFps || 30 }
  postToFrame(wbIframe, st)
  postToFrame(visIframe, st)
  postToFrame(codeIframe, st)
}
function togglePreviewMute() {
  previewMuted.value = !previewMuted.value
  pushPreviewMuteState()
}
function submitSceneImportUrl() {
  const u = sceneUrlInput.value.trim()
  if (!/^https:\/\//i.test(u)) {
    emit('toast', '链接导入仅支持 https:// 开头的 .zip 或 .html 互动壁纸地址', 'error')
    return
  }
  emit('import-scene-url', u)
  sceneUrlInput.value = ''
  sceneUrlOpen.value = false
}
watch(subView, (v, oldV) => {
  if (oldV === 'library') libraryScrollTop = libraryScroll.value?.scrollTop ?? 0
  if (v === 'library' && oldV) nextTick(() => {
    if (libraryScroll.value) libraryScroll.value.scrollTop = libraryScrollTop
  })
  emit('subview-change', v)
  stageExpanded.value = false
  if (oldV === 'workbench' && v !== 'workbench' && simSyncDesktop.value) {
    simSyncDesktop.value = false
    simPopoverOpen.value = false
    emit('sim-env', { enabled: false, env: {} })
  }
}, { immediate: true })
const selectedId = ref('aurora-clock')
const wbIframe = ref(null)
const visIframe = ref(null)
const codeIframe = ref(null)

// Environment simulator state (collapsed inside sleek dropdown popover)
const simAnchorEl = ref(null)
const simPopoverOpen = ref(false)
const simMode = ref(false)
const simHour = ref(12.5)
const simWeather = ref('clear')
const simTemp = ref(24)
const confirmDelSceneId = ref('')
let confirmDelSceneTimer = 0

function fillStyle(v, min, max) {
  const lo = Number(min ?? 0)
  const hi = Number(max ?? 100)
  const p = hi > lo ? Math.max(0, Math.min(100, ((Number(v) - lo) / (hi - lo)) * 100)) : 0
  return { '--fill': p + '%' }
}
function requestDeleteScene(id) {
  if (confirmDelSceneId.value === id) {
    confirmDelSceneId.value = ''
    clearTimeout(confirmDelSceneTimer)
    emit('delete-scene', id)
    return
  }
  confirmDelSceneId.value = id
  clearTimeout(confirmDelSceneTimer)
  confirmDelSceneTimer = setTimeout(() => { confirmDelSceneId.value = '' }, 3000)
}
function onDocMouseDown(e) {
  if (!simPopoverOpen.value) return
  if (simAnchorEl.value && simAnchorEl.value.contains(e.target)) return
  simPopoverOpen.value = false
}
const controlPages = ref([])
const pondActive = computed(() => selectedScene.value?.builtin && selectedScene.value.id === 'koi-pond')
const controlTimeout = ref(false)
let controlTimer = 0
function requestControls(attempt=0) {
  clearTimeout(controlTimer)
  if (subView.value !== 'workbench' || !wbIframe.value) return
  controlTimeout.value = false
  postToFrame(wbIframe,{type:'controlsRequest'})
  if (!pondActive.value || controlPages.value.length) return
  if (attempt<4) controlTimer=setTimeout(()=>requestControls(attempt+1),[250,500,1000,1800][attempt])
  else controlTimeout.value=true
}
const groupName = ref('')
const propertyGroups = computed(() => [...new Set((selectedScene.value?.properties || []).map(p => String(p.group || '常规')))])
const visibleFields = computed(() => (selectedScene.value?.properties || []).filter(p =>
  String(p.group || '常规') === (groupName.value || propertyGroups.value[0])))
function validPages(pages) {
  return Array.isArray(pages) && pages.length > 0 && pages.length <= 8 && pages.every(p =>
    typeof p?.title === 'string' && p.title.length <= 32 && Array.isArray(p.rows) && p.rows.length <= 40 &&
    p.rows.every(r => typeof r?.label === 'string' && r.label.length <= 80 && Array.isArray(r.items) && r.items.length <= 16 &&
      r.items.every(i => typeof i?.id === 'string' && i.id.length <= 64 &&
        ['button','range','select','color'].includes(i.type) && (!i.swatch || /^#[a-f0-9]{6}$/i.test(i.swatch)) &&
        (i.type !== 'select' || (Array.isArray(i.options) && i.options.length <= 100 && i.options.every(o => Array.isArray(o) && o.length === 2))))))
}
const zenReadingStatus = ref('')
const zenReadingActive = ref(false)
const isZen = computed(() => selectedScene.value?.builtin && selectedScene.value.id === 'zen-pavilion')
function clearZenReading() {
  zenReadingStatus.value = ''
  zenReadingActive.value = false
}
function listenZen() {
  if (!isZen.value || !wbIframe.value) return
  if (!zenReadingActive.value && previewMuted.value) togglePreviewMute()
  postToFrame(wbIframe, { type: 'zenListen', stop: zenReadingActive.value })
}
function setZenClip(value) {
  if (!isZen.value) return
  postToFrame(wbIframe, { type: 'zenListen', stop: true })
  clearZenReading()
  onPropChange('readingClip', value)
}
async function pickZenClip(e) {
  const field = e.target, file = field.files?.[0]
  field.value = ''
  if (!file || !isZen.value) return
  const format = { mp3: 'mpeg', wav: 'wav', ogg: 'ogg' }[file.name.split('.').pop().toLowerCase()]
  if (!format || !file.size || file.size > 255 * 1024) {
    emit('toast', '请选择 255 KB 以内的 MP3、WAV 或 OGG 录音', 'error')
    return
  }
  const target = screenIndex.value
  try {
    const clip = await new Promise((resolve, reject) => {
      const reader = new FileReader()
      reader.onerror = reader.onabort = reject
      reader.onload = () => resolve(reader.result)
      reader.readAsDataURL(new Blob([file], { type: 'audio/' + format }))
    })
    const sample = new Audio()
    try {
      await new Promise((resolve, reject) => {
        sample.onloadedmetadata = resolve
        sample.onerror = reject
        sample.preload = 'metadata'
        sample.src = clip
      })
      if (!(sample.duration > 0 && sample.duration <= 60)) throw new Error('duration')
    } finally {
      sample.onerror = sample.onloadedmetadata = null
      sample.removeAttribute('src')
      sample.load()
    }
    if (!field.isConnected || target !== screenIndex.value || !isZen.value) return
    setZenClip(clip)
    emit('toast', '已导入本地录音', 'ok')
  } catch {
    emit('toast', '录音无法读取或超过 60 秒，原设置已保留', 'error')
  }
}
function onCodeWindowMsg(e) {
  hw.onFrameMessage(e)
  if (wbIframe.value && e.source === wbIframe.value.contentWindow) {
    if (isZen.value && e.origin === 'https://scenes.ccwall.local' && e.data?.zenReading === 1) {
      zenReadingStatus.value = typeof e.data.msg === 'string' ? e.data.msg.slice(0, 90) : ''
      zenReadingActive.value = e.data.playing === true
      return
    }
    if (pondActive.value && e.data?.pondControlsReady) {
      wbLoaded.value = true
      pushWorkbenchState()
      requestControls()
    }
    if (pondActive.value && [30,60].includes(e.data?.pondFps) && props.sceneFps!==e.data.pondFps)
      emit('set-scene-fps', e.data.pondFps)
    if (e.data?.ccwallControls === 1 && validPages(e.data.pages)) {
      clearTimeout(controlTimer)
      controlTimeout.value=false
      controlPages.value = e.data.pages
      if (pondActive.value) wbLoaded.value=true
    }
    if (e.data?.ccwallFocusControls) stageExpanded.value = false
    if (e.data?.ccwallValue === 1 && (selectedScene.value?.properties || []).some(p => p.key === e.data.key)
        && ['number','boolean','string'].includes(typeof e.data.value) && propValues[e.data.key] !== e.data.value)
      onPropChange(e.data.key, e.data.value)
  }
  if (e.source === wbIframe.value?.contentWindow && selectedScene.value?.id === 'koi-pond' && selectedScene.value.builtin) {
    const data = e.data?.pondSettings
    if (typeof data === 'string' && data.length < 16384 && data !== propValues.pondSettings) {
      if (e.data.pondInitial) {
        if (e.data.epoch===propsEpoch && !propValues.pondSettings) propValues.pondSettings=data
      } else onPropChange('pondSettings', data, false)
    }
    return
  }
  if (!e || !codeIframe.value || e.source !== codeIframe.value.contentWindow) return
  if (e.data?.ccStudioV1 === true) { studio.handle(e.data); return }
  if (e.data && typeof e.data.__ccwallCodeErr === 'string') {
    codeError.value = e.data.__ccwallCodeErr
  }
}
onMounted(() => {
  document.addEventListener('mousedown', onDocMouseDown)
  window.addEventListener('message', onCodeWindowMsg)
})
onBeforeUnmount(() => {
  if (codeDirty.value) saveDraftToSession()
  pendingCodeRequest = ''
  clearTimeout(controlTimer)
  document.removeEventListener('mousedown', onDocMouseDown)
  window.removeEventListener('message', onCodeWindowMsg)
  clearTimeout(confirmDelSceneTimer)
  flushPendingProps()
  if (simSyncDesktop.value) {
    emit('sim-env', { enabled: false, env: {} })
  }
})
const simSummaryLabel = computed(() => {
  if (!simMode.value) return '本机时间'
  const w = WEATHER_OPTIONS.find((x) => x.key === simWeather.value) || WEATHER_OPTIONS[0]
  return `模拟 · ${formatHour(simHour.value)} ${w.label} ${Math.round(simTemp.value)}°C`
})

// Workbench dynamic props
const propValues = reactive({})

// Route A · Zero-code visual creator state
const visual = reactive({
  name: '我的互动特效壁纸',
  bgPath: '',
  bgUrl: '',
  bgIsVideo: false,
  clickRipple: true,
  cursorTrail: true,
  particleStyle: 'auto',
  particleDensity: 48,
  parallax: 16,
  accentColor: '#38bdf8',
  showClock: true
})
const visualSrcdoc = ref('')

// Route B · Code workshop state
const codeTab = ref('html') // html | manifest | assets | sdk
const codeDraft = reactive({
  id: 'my-canvas-scene',
  name: '自定义代码互动壁纸',
  html: '',
  manifest: ''
})
const codeSrcdoc = ref('')
const studio = useStudio({
  draft: codeDraft, frame: codeIframe, refresh: reloadCodePreview, changed: onCodeEdit,
  notify: msg => emit('toast', msg, 'info')
})
const draftWarning = ref(false)
const unreadable = ref(false)


const WEATHER_OPTIONS = [
  { key: 'clear', label: '晴朗', desc: '晴朗', temp: 24 },
  { key: 'cloudy', label: '多云', desc: '多云', temp: 20 },
  { key: 'rain', label: '细雨', desc: '细雨', temp: 16 },
  { key: 'snow', label: '降雪', desc: '降雪', temp: -2 }
]
const TIME_PRESETS = [
  { label: '清晨', hour: 6.5 },
  { label: '正午', hour: 12.5 },
  { label: '黄昏', hour: 18.25 },
  { label: '深夜', hour: 22.5 }
]
const PARTICLE_LABELS = {
  auto: '自动跟随时间与天气',
  sakura: '漫天樱花瓣',
  firefly: '夏夜萤火虫',
  snow: '冬日飘雪',
  rain: '斜落细雨',
  none: '关闭氛围粒子'
}

import SDK_DOC from '../scene-guide.md?raw'
import exampleHtml from '../starter/index.html?raw'
import exampleManifest from '../starter/scene.json?raw'
import hardwareExampleHtml from '../starter-hardware/index.html?raw'
import hardwareExampleManifest from '../starter-hardware/scene.json?raw'
import audioExampleHtml from '../starter-audio-spectrum/index.html?raw'
import audioExampleManifest from '../starter-audio-spectrum/scene.json?raw'
import { extraCodeTemplate } from '../extraCodeTemplates.js'
import { validateCodeSceneManifest } from '../sceneManifestCheck.js'
import EXTRA_SDK_DOC from '../scene-guide-extra.md?raw'
const FULL_SDK_DOC = SDK_DOC + '\n\n' + EXTRA_SDK_DOC

const selectedScene = computed(() => {
  return props.scenes.find((s) => s.id === selectedId.value) || props.scenes[0] || null
})

// Item 39: distinguish fixed 16:9 vs native/declared aspect ratio
const stageFrameStyle = computed(() => {
  if (previewAspect.value === '16:9') return { aspectRatio: '16 / 9' }
  if (previewAspect.value === 'native') {
    const sc = selectedScene.value
    if (sc && typeof sc.aspectRatio === 'string' && /^\d+\s*[:/]\s*\d+$/.test(sc.aspectRatio)) {
      return { aspectRatio: sc.aspectRatio.replace(':', ' / ') }
    }
    const m = (props.monitors && props.monitors[0]) || null
    const mw = (m && m.w > 0) ? m.w : (window.screen?.width || 16)
    const mh = (m && m.h > 0) ? m.h : (window.screen?.height || 9)
    return { aspectRatio: `${mw} / ${mh}` }
  }
  return {}
})

function isFlagship(sc) {
  return !!(sc && FLAGSHIP_IDS.has(sc.id))
}

function cardTags(sc) {
  if (Array.isArray(sc.tags) && sc.tags.length) return sc.tags.slice(0, 3)
  return (sc.features || []).slice(0, 3).map(featureLabel)
}

function optValue(opt) {
  return (opt && typeof opt === 'object') ? opt.value : opt
}

function optLabel(opt) {
  if (opt && typeof opt === 'object') return opt.label || opt.value
  return PARTICLE_LABELS[opt] || opt
}

function formatHour(h) {
  const hh = Math.floor(h) % 24
  const mm = Math.round((h - Math.floor(h)) * 60) % 60
  return `${String(hh).padStart(2, '0')}:${String(mm).padStart(2, '0')}`
}

function buildCurrentEnvPayload() {
  if (simMode.value) {
    const w = WEATHER_OPTIONS.find((x) => x.key === simWeather.value) || WEATHER_OPTIONS[0]
    return {
      __ccwallScene: true,
      type: 'env',
      safeArea: { top: 0, right: 0, bottom: 0, left: 0 },
      time: {
        hour: Math.floor(simHour.value),
        minute: Math.round((simHour.value % 1) * 60),
        hourFloat: Number(simHour.value),
        timeText: formatHour(simHour.value),
        dateText: '模拟时刻',
        simulated: true
      },
      weather: {
        city: '模拟',
        kind: w.key,
        desc: simTemp.value <= 0 && w.key === 'clear' ? '晴冷结冰' : w.desc,
        temp: Number(simTemp.value),
        wind: w.key === 'rain' ? 14 : 6,
        simulated: true
      }
    }
  }
  const now = new Date()
  return {
    __ccwallScene: true,
    type: 'env',
    safeArea: { top: 0, right: 0, bottom: 0, left: 0 },
    time: {
      hour: now.getHours(),
      minute: now.getMinutes(),
      hourFloat: now.getHours() + now.getMinutes() / 60,
      timeText: `${String(now.getHours()).padStart(2, '0')}:${String(now.getMinutes()).padStart(2, '0')}`,
      dateText: `${String(now.getMonth() + 1).padStart(2, '0')}月${String(now.getDate()).padStart(2, '0')}日`,
      simulated: false
    },
    weather: props.weather || (selectedScene.value?.id === 'zen-pavilion' ? null : { city: '', kind: 'clear', desc: '晴朗', temp: 22, wind: 6 })
  }
}

function postToFrame(frameRef, msg) {
  const el = frameRef?.value || frameRef
  if (!el || !el.contentWindow) return
  try {
    el.contentWindow.postMessage({ __ccwallScene: true, ...msg }, '*')
  } catch (err) {}
}

const targetDevice = ref('')
const screenIndex = computed(() => props.monitors.find(m=> (m.device || String(m.index)) === targetDevice.value)?.index ?? -1)
const drafts = new Map()
const draftKey = sc => JSON.stringify([sc.id,targetDevice.value])
function savedFor(sc) {
  if (!sc) return {}
  return drafts.get(draftKey(sc)) ?? sc.screenProps?.[screenIndex.value] ?? sc.savedProps ?? {}
}
function selectScreen(device) {
  flushPendingProps()
  targetDevice.value = device
  loadSceneProps(selectedScene.value)
  pushWorkbenchState()
  requestControls()
}
watch(() => props.monitors, () => {
  if (!targetDevice.value) return
  if (screenIndex.value < 0) {
    clearTimeout(propPersistTimer)
    pendingPropPersist=null
  } else if (pendingPropPersist) pendingPropPersist.monitor=screenIndex.value
  if (screenIndex.value < 0 || props.monitors.length < 2) selectScreen('')
})
function loadSceneProps(sc) {
  for (const k of Object.keys(propValues)) delete propValues[k]
  if (!sc) return
  if (sc.id === 'koi-pond' && sc.builtin) {
    if (savedFor(sc).pondSettings) propValues.pondSettings = savedFor(sc).pondSettings
    return
  }
  const defs = {}
  for (const p of sc.properties || []) defs[p.key] = p.default
  Object.assign(propValues, defs, savedFor(sc))
}

function openWorkbench(sc) {
  flushPendingProps()
  const prevId = selectedId.value
  if (sc) selectedId.value = sc.id
  if (selectedId.value !== prevId || subView.value !== 'workbench') {
    wbLoaded.value = false
    clearTimeout(controlTimer)
    controlTimeout.value=false
    controlPages.value=[]
    // Item 31: reset temporary per-scene environment simulation when switching scenes!
    if (simScope.value === 'scene' && simMode.value && selectedId.value !== prevId) {
      simMode.value = false
      if (simSyncDesktop.value) {
        simSyncDesktop.value = false
        emit('sim-env', { enabled: false, env: {} })
      }
    }
  }
  loadSceneProps(selectedScene.value)
  subView.value = 'workbench'
  nextTick(pushWorkbenchState)
}

watch(selectedId, () => { flushPendingProps(); controlPages.value = []; groupName.value = '' })
watch(() => props.scenes, () => { drafts.clear() })
watch(() => selectedScene.value?.screenProps?.[screenIndex.value]?.pondSettings ?? selectedScene.value?.savedProps?.pondSettings, value => {
  if (!pendingPropPersist && !drafts.has(draftKey(selectedScene.value || {})) && value && selectedScene.value?.builtin && selectedScene.value.id === 'koi-pond' && propValues.pondSettings !== value) {
    propValues.pondSettings = value
    pushWorkbenchState()
  }
})
watch([selectedId, subView, screenIndex, previewMuted], clearZenReading)
function onWbIframeLoad(e) {
  clearZenReading()
  hw.loadWorkbench(e)
  const frame=wbIframe.value
  pushWorkbenchState()
  requestControls()
  if (!pondActive.value) {
    setTimeout(() => {
      if (!frame || frame!==wbIframe.value) return
      pushWorkbenchState()
      wbLoaded.value = true
    },120)
  } else if (controlPages.value.length) wbLoaded.value=true
}

let propsEpoch=0
function pushWorkbenchState() {
  postToFrame(wbIframe, { type: 'props', props: { ...propValues }, epoch: ++propsEpoch })
  postToFrame(wbIframe, buildCurrentEnvPayload())
  postToFrame(wbIframe, { type: 'state', paused: false, muted: !!previewMuted.value, volume: previewMuted.value ? 0 : 45, targetFps: props.sceneFps || 30 })
}

let propPersistTimer = 0
let pendingPropPersist = null
function flushPendingProps() {
  if (propPersistTimer) { clearTimeout(propPersistTimer); propPersistTimer = 0 }
  if (pendingPropPersist) {
    emit('update-props', pendingPropPersist)
    pendingPropPersist = null
  }
}
function onPropChange(key, val, echo = true) {
  propValues[key] = val
  if (echo) postToFrame(wbIframe, { type: 'props', props: { ...propValues } })
  if (selectedScene.value) {
    if (screenIndex.value<0) {
      for (const m of props.monitors) drafts.set(JSON.stringify([selectedScene.value.id,m.device || String(m.index)]),{ ...propValues })
    }
    drafts.set(draftKey(selectedScene.value), { ...propValues })
    pendingPropPersist = { sceneId: selectedScene.value.id, props: { ...propValues }, monitor: screenIndex.value }
    if (propPersistTimer) clearTimeout(propPersistTimer)
    propPersistTimer = setTimeout(flushPendingProps, 250)
  }
}

function resetWorkbenchProps() {
  if (isZen.value) {
    postToFrame(wbIframe, { type: 'zenListen', stop: true })
    clearZenReading()
  }
  const sc = selectedScene.value
  if (!sc) return
  if (propPersistTimer) { clearTimeout(propPersistTimer); propPersistTimer = 0; pendingPropPersist = null }
  if (sc.id === 'koi-pond' && sc.builtin) {
    postToFrame(wbIframe, { type: 'pondReset' })
    emit('toast', '已恢复默认参数', 'ok')
    return
  }
  postToFrame(wbIframe, {type:'controlsReset'})
  for (const p of sc.properties || []) propValues[p.key] = p.default
  postToFrame(wbIframe, { type: 'props', props: { ...propValues } })
  drafts.set(draftKey(sc), { ...propValues })
  emit('update-props', { sceneId: sc.id, props: { ...propValues }, monitor: screenIndex.value })
  emit('toast', '已恢复默认参数', 'ok')
}

function applySelectedToDesktop() {
  const sc = selectedScene.value
  if (!sc) return
  flushPendingProps()
  emit('apply-scene', { sceneId: sc.id, props: { ...propValues }, monitor: screenIndex.value })
}

function pushEnvSim() {
  const payload = buildCurrentEnvPayload()
  postToFrame(wbIframe, payload)
  postToFrame(visIframe, payload)
  postToFrame(codeIframe, payload)
  // Item 34: only push env simulation to live desktop when user explicitly toggles sync!
  if (simSyncDesktop.value) {
    emit('sim-env', { enabled: simMode.value, env: payload })
  }
}
function toggleSimSyncDesktop() {
  simSyncDesktop.value = !simSyncDesktop.value
  if (simSyncDesktop.value) {
    emit('sim-env', { enabled: simMode.value, env: buildCurrentEnvPayload() })
  } else {
    emit('sim-env', { enabled: false, env: {} })
  }
}
function pushCodeState() {
  let parsedProps = {}
  try {
    const m = JSON.parse(codeDraft.manifest || '{}')
    for (const p of (m.properties || [])) parsedProps[p.key] = p.default
  } catch (_) {}
  postToFrame(codeIframe, { type: 'props', props: parsedProps })
  postToFrame(codeIframe, buildCurrentEnvPayload())
  postToFrame(codeIframe, { type: 'state', paused: false, muted: !!previewMuted.value, volume: previewMuted.value ? 0 : 45, targetFps: props.sceneFps || 30 })
}

function setTimePreset(h) {
  simMode.value = true
  simHour.value = h
  pushEnvSim()
}

function setWeatherSim(k) {
  simMode.value = true
  simWeather.value = k
  const w = WEATHER_OPTIONS.find((x) => x.key === k)
  if (w) simTemp.value = w.temp
  pushEnvSim()
}

function applyWinterFreezePreset() {
  simMode.value = true
  simWeather.value = 'snow'
  simTemp.value = -5
  simHour.value = 10.5
  pushEnvSim()
}

// ── Route A: Zero-Code Visual Creator ──
function buildVisualSceneHtml(bgSrc, isVideo) {
  const safeBg = JSON.stringify(bgSrc || '__CCWALL_BG_SRC__')
  const safeCfg = JSON.stringify({
    clickRipple: visual.clickRipple,
    cursorTrail: visual.cursorTrail,
    particleStyle: visual.particleStyle,
    particleDensity: Number(visual.particleDensity),
    parallax: Number(visual.parallax),
    accentColor: visual.accentColor,
    showClock: visual.showClock
  })
  return `<!DOCTYPE html><html lang="zh-CN"><head><meta charset="UTF-8"><style>
*{box-sizing:border-box;margin:0;padding:0;user-select:none}
html,body{width:100%;height:100%;overflow:hidden;background:#0b1120;font-family:"Segoe UI","Microsoft YaHei UI",sans-serif}
#bg{position:fixed;inset:-32px;background:radial-gradient(circle at 28% 24%,#1e3a5f 0%,#0f172a 58%,#060913 100%);transition:transform .14s ease-out}
#bg img,#bg video{position:absolute;inset:0;width:100%;height:100%;object-fit:cover;display:none}
canvas{position:fixed;inset:0;width:100%;height:100%;display:block}
#hud{position:fixed;left:34px;bottom:28px;color:rgba(248,250,252,.92);text-shadow:0 4px 20px rgba(0,0,0,.52);pointer-events:none;transition:opacity .3s}
#hud.hidden{opacity:0}#ht{font-size:clamp(32px,4.8vw,64px);font-weight:200;letter-spacing:.05em}#hs{margin-top:4px;font-size:14px;opacity:.85}
</style></head><body>
<div id="bg"><img id="bi" alt=""><video id="bv" muted loop autoplay playsinline></video></div>
<canvas id="c"></canvas>
<div id="hud"><div id="ht">12:00</div><div id="hs">北京 · 晴朗 22°C</div></div>
<script>(function(){
if(!window.ccwall||!window.ccwall.__v1){const L={pointer:[],env:[],props:[],state:[]};const emit=(k,p)=>(L[k]||[]).forEach(f=>{try{f(p)}catch(e){}});window.ccwall={__v1:true,onPointer:f=>L.pointer.push(f),onEnv:f=>L.env.push(f),onProps:f=>L.props.push(f),onState:f=>L.state.push(f),getState:()=>({}),__dispatch:m=>{if(m&&m.type)emit(m.type,m.type==='props'?(m.props||{}):m)}};window.addEventListener('message',e=>{if(e.data&&e.data.__ccwallScene)window.ccwall.__dispatch(e.data)})}
const BG=${safeBg},ISV=${isVideo ? 'true' : 'false'},EMPTY_BG='__CCWALL_'+'BG_SRC__';
const cfg=Object.assign(${safeCfg},{bgUrl:BG,bgIsVideo:ISV});
const bg=document.getElementById('bg'),bi=document.getElementById('bi'),bv=document.getElementById('bv'),c=document.getElementById('c'),ctx=c.getContext('2d'),hud=document.getElementById('hud'),ht=document.getElementById('ht'),hs=document.getElementById('hs');
let env={time:null,weather:{city:'北京',kind:'clear',desc:'晴朗',temp:22},safeArea:{top:0,right:0,bottom:0,left:0}},paused=false,targetFps=30,W=1280,H=720,DPR=1,raf=0,lt=0,fa=0,lastHt='',lastHs='';
const rips=[],trs=[],pts=[];
function releaseVid(){try{bv.pause()}catch(_){}if(bv.getAttribute('src')){bv.removeAttribute('src');try{bv.load()}catch(_){}}bv.style.display='none'}
function applySa(){const sa=env.safeArea||{};hud.style.left=((sa.left||0)+34)+'px';hud.style.bottom=((sa.bottom||0)+28)+'px'}
function setBg(s,v){if(!s||s===EMPTY_BG){bi.style.display='none';releaseVid();return}if(v){bi.style.display='none';bv.style.display='block';if(bv.getAttribute('src')!==s){bv.src=s;if(!paused&&!document.hidden)bv.play().catch(()=>{})}}else{releaseVid();bi.style.display='block';if(bi.getAttribute('src')!==s)bi.src=s}}
function mode(){if(cfg.particleStyle!=='auto')return cfg.particleStyle;const wk=env.weather&&env.weather.kind;if(wk==='rain'||wk==='storm')return'rain';if(wk==='snow')return'snow';const hr=env.time&&env.time.hourFloat!==undefined?env.time.hourFloat:new Date().getHours();return(hr>=19||hr<6)?'firefly':'sakura'}
function syncPts(){const n=mode()==='none'?0:Math.round(cfg.particleDensity||48);while(pts.length<n)pts.push({x:Math.random()*W,y:Math.random()*H,r:2+Math.random()*4,sp:24+Math.random()*54,p:Math.random()*6.28});if(pts.length>n)pts.length=n}
function resize(){DPR=Math.min(window.devicePixelRatio||1,2);W=Math.max(320,window.innerWidth);H=Math.max(200,window.innerHeight);c.width=Math.round(W*DPR);c.height=Math.round(H*DPR);ctx.setTransform(DPR,0,0,DPR,0,0);syncPts()}
function onPtr(ev){if(paused)return;const x=ev.x??(ev.nx!==undefined?ev.nx*W:W*.5),y=ev.y??(ev.ny!==undefined?ev.ny*H:H*.5);const p=Number(cfg.parallax||0);bg.style.transform=p>0?'translate3d('+((.5-x/W)*p)+'px,'+((.5-y/H)*p)+'px,0) scale(1.04)':'none';if(ev.event==='click'&&cfg.clickRipple){for(let i=0;i<3;i++){if(rips.length>36)rips.shift();rips.push({x,y,r:4,mr:128-i*24,d:i*.11})}}else if(ev.event==='move'&&cfg.cursorTrail){if(trs.length>64)trs.shift();trs.push({x,y,vx:(Math.random()-.5)*28,vy:(Math.random()-.5)*28-8,r:2+Math.random()*2.6,l:1})}}
function step(dt){ctx.clearRect(0,0,W,H);const m=mode();syncPts();for(const p of pts){p.p+=dt*1.4;if(m==='rain'){p.y+=p.sp*11*dt;p.x-=p.sp*1.8*dt;ctx.strokeStyle='rgba(210,238,255,.45)';ctx.lineWidth=1.1;ctx.beginPath();ctx.moveTo(p.x,p.y);ctx.lineTo(p.x+3.5,p.y-20);ctx.stroke()}else if(m==='snow'){p.y+=p.sp*.9*dt;p.x+=Math.sin(p.p)*22*dt;ctx.fillStyle='rgba(248,252,255,.82)';ctx.beginPath();ctx.arc(p.x,p.y,p.r*.6,0,6.28);ctx.fill()}else if(m==='sakura'){p.y+=p.sp*.72*dt;p.x+=(16+Math.sin(p.p)*24)*dt;ctx.save();ctx.translate(p.x,p.y);ctx.rotate(p.p);ctx.fillStyle='rgba(255,196,222,.76)';ctx.beginPath();ctx.ellipse(0,0,p.r*1.3,p.r*.65,0,0,6.28);ctx.fill();ctx.restore()}else if(m==='firefly'){p.x+=Math.sin(p.p*.7)*24*dt;p.y+=Math.cos(p.p*.6)*18*dt;const gl=.3+.7*Math.max(0,Math.sin(p.p*1.5));const g=ctx.createRadialGradient(p.x,p.y,.4,p.x,p.y,p.r*3.8);g.addColorStop(0,'rgba(255,244,170,'+gl+')');g.addColorStop(1,'rgba(255,220,90,0)');ctx.fillStyle=g;ctx.beginPath();ctx.arc(p.x,p.y,p.r*3.8,0,6.28);ctx.fill()}if(p.y>H+20){p.y=-16;p.x=Math.random()*W}if(p.x<-20)p.x=W+16;if(p.x>W+20)p.x=-16}
for(let i=trs.length-1;i>=0;i--){const tr=trs[i];tr.l-=dt*1.3;tr.x+=tr.vx*dt;tr.y+=tr.vy*dt;if(tr.l<=0){trs.splice(i,1);continue}ctx.save();ctx.globalAlpha=tr.l*.85;ctx.fillStyle=cfg.accentColor;ctx.beginPath();ctx.arc(tr.x,tr.y,tr.r*tr.l,0,6.28);ctx.fill();ctx.restore()}
for(let i=rips.length-1;i>=0;i--){const rp=rips[i];if(rp.d>0){rp.d-=dt;continue}rp.r+=112*dt;const lf=1-rp.r/rp.mr;if(lf<=0){rips.splice(i,1);continue}ctx.save();ctx.globalAlpha=lf*.74;ctx.strokeStyle=cfg.accentColor;ctx.lineWidth=2*lf;ctx.beginPath();ctx.arc(rp.x,rp.y,rp.r,0,6.28);ctx.stroke();ctx.restore()}
hud.classList.toggle('hidden',!cfg.showClock);if(cfg.showClock){const d=new Date();const nt=env.time&&env.time.timeText?env.time.timeText:(String(d.getHours()).padStart(2,'0')+':'+String(d.getMinutes()).padStart(2,'0'));const w=env.weather||{};const ns=(w.city||'北京')+' · '+(w.desc||'晴朗')+' '+Math.round(w.temp??22)+'°C';if(nt!==lastHt){lastHt=nt;ht.textContent=nt}if(ns!==lastHs){lastHs=ns;hs.textContent=ns}}}
function loop(ts){if(paused||document.hidden){raf=0;return}const rdt=lt?Math.min(.08,(ts-lt)/1000):.016;lt=ts;const ms=targetFps>=55?0:(1/Math.max(15,targetFps));fa+=rdt;if(fa>=ms){const dt=Math.min(.06,fa);fa=0;step(dt)}raf=requestAnimationFrame(loop)}
const start=()=>{if(!raf&&!paused&&!document.hidden){lt=0;fa=0;raf=requestAnimationFrame(loop);if(bv.style.display==='block'&&bv.getAttribute('src'))bv.play().catch(()=>{})}},stop=()=>{if(raf){cancelAnimationFrame(raf);raf=0}try{bv.pause()}catch(_){}};
window.ccwall.onPointer(onPtr);window.ccwall.onProps(p=>{Object.assign(cfg,p);if(p.bgUrl!==undefined)setBg(p.bgUrl,!!p.bgIsVideo);syncPts()});window.ccwall.onEnv(e=>{env=Object.assign({},env,e);applySa()});window.ccwall.onState(s=>{paused=!!s.paused;if(s.targetFps!==undefined)targetFps=Number(s.targetFps)||30;if(paused)stop();else start()});
c.addEventListener('pointerdown',e=>onPtr({event:'click',x:e.clientX,y:e.clientY}));c.addEventListener('pointermove',e=>onPtr({event:'move',x:e.clientX,y:e.clientY}));document.addEventListener('visibilitychange',()=>document.hidden?stop():start());window.addEventListener('beforeunload',()=>{stop();releaseVid()});window.addEventListener('resize',resize);applySa();setBg(BG,ISV);resize();start();
})();<\/script></body></html>`
}

function openVisualCreator() {
  subView.value = 'visual'
  if (!visualSrcdoc.value) visualSrcdoc.value = buildVisualSceneHtml(visual.bgUrl, visual.bgIsVideo)
  nextTick(pushVisualProps)
}

function pushVisualProps() {
  postToFrame(visIframe, {
    type: 'props',
    props: {
      clickRipple: visual.clickRipple,
      cursorTrail: visual.cursorTrail,
      particleStyle: visual.particleStyle,
      particleDensity: Number(visual.particleDensity),
      parallax: Number(visual.parallax),
      accentColor: visual.accentColor,
      showClock: visual.showClock,
      bgUrl: visual.bgUrl,
      bgIsVideo: visual.bgIsVideo
    }
  })
  postToFrame(visIframe, buildCurrentEnvPayload())
  postToFrame(visIframe, { type: 'state', paused: false, muted: !!previewMuted.value, volume: previewMuted.value ? 0 : 45, targetFps: props.sceneFps || 30 })
}

function useLibraryBg(it) {
  if (!it) return
  visual.bgPath = it.localPath || ''
  visual.bgIsVideo = !!it.isVideo
  if (it.localPath) {
    // Request WIC base64 / virtual host preview from C++ backend so srcdoc iframe renders immediately
    visual.bgUrl = fileUrl(it.localPath)
    emit('preview-media',it.localPath)
  } else {
    visual.bgUrl = it.isVideo ? it.video : (it.preview || it.thumb || '')
  }
  pushVisualProps()
}

function saveVisualScene(applyAfter = false) {
  const id = 'fx-' + Array.from(crypto.getRandomValues(new Uint32Array(3)), v => v.toString(36)).join('-')
  const sceneMeta = {
    schema: 'ccwall-scene/v1',
    id,
    name: (visual.name || '我的互动特效壁纸').trim(),
    author: '零代码工坊',
    version: '1.0.0',
    description: '由零代码「底图 + 互动特效」可视化创作生成',
    entry: 'index.html',
    features: ['pointer', 'time', 'weather'],
    tags: ['我的创作', '互动特效'],
    properties: [
      { key: 'clickRipple', label: '点击水波涟漪', type: 'toggle', default: visual.clickRipple },
      { key: 'cursorTrail', label: '鼠标流光粒子', type: 'toggle', default: visual.cursorTrail },
      { key: 'particleStyle', label: '氛围粒子类型', type: 'select', options: ['auto', 'sakura', 'firefly', 'snow', 'rain', 'none'], default: visual.particleStyle },
      { key: 'particleDensity', label: '粒子密度', type: 'slider', min: 10, max: 120, step: 5, default: Number(visual.particleDensity) },
      { key: 'parallax', label: '3D 鼠标微视差', type: 'slider', min: 0, max: 36, step: 2, default: Number(visual.parallax) },
      { key: 'accentColor', label: '流光主色调', type: 'color', default: visual.accentColor },
      { key: 'showClock', label: '悬浮时钟与天气', type: 'toggle', default: visual.showClock }
    ]
  }
  const html = buildVisualSceneHtml(visual.bgPath ? '__CCWALL_BG_SRC__' : visual.bgUrl, visual.bgIsVideo)
  emit('save-scene', {
    scene: sceneMeta,
    html,
    bgLocalPath: visual.bgPath || '',
    props: {
      clickRipple: visual.clickRipple,
      cursorTrail: visual.cursorTrail,
      particleStyle: visual.particleStyle,
      particleDensity: Number(visual.particleDensity),
      parallax: Number(visual.parallax),
      accentColor: visual.accentColor,
      showClock: visual.showClock
    },
    applyAfter
  })
}

// ── Route B: Code Workshop (Draft Protection + Stale-Response Guard) ──
let codeReadSeq = 0
const activeCodeReadReqId = ref('')
const codeSourceSceneId = ref('')
const codeDirty = ref(false)
const codeRestorableDraft = ref(null)
const codeError = ref('')
let codeRevision = 0
let codeSaveSerial = 0
let pendingCodeRequest = ''
let newDraftId = 'new'
const offeredDraftId = ref('')
const availableDrafts = ref([])
function activeDraftId() { return codeSourceSceneId.value || newDraftId }

const draftPrefix = 'ccwall_code_draft_v1:'
function draftKeyFor(id) { return draftPrefix + (id || 'default') }
// Keep large asset strings out of the editor's per-keystroke draft.
let stagedFiles = null
const codeRestorableText = ref(null)
function removeDraftData(key) {
  try {
    for (const suffix of ['', ':files', ':next', ':text']) sessionStorage.removeItem(key + suffix)
  } catch {}
}
function saveDraftToSession() {
  if (!codeDirty.value) return
  const key = draftKeyFor(activeDraftId())
  const { files, stage } = studio.project
  const text = { id: codeDraft.id, name: codeDraft.name, html: codeDraft.html, manifest: codeDraft.manifest, ts: Date.now() }
  let stagedKey = ''
  try {
    const prior = JSON.parse(sessionStorage.getItem(key) || 'null')
    const oldSlot = prior?.fileSlot === ':next' ? ':next' : ':files'
    let fileSlot = oldSlot
    if (files.length && stagedFiles !== files) {
      if (files.reduce((n, f) => n + f.size, 0) > 3 * 1024 * 1024) throw Error('draft-size')
      // Publish the new manifest last. A quota error must leave the old pair intact.
      fileSlot = prior?.hasFiles && oldSlot === ':files' ? ':next' : ':files'
      stagedKey = key + fileSlot
      sessionStorage.setItem(stagedKey, JSON.stringify(files.map(({name,b64}) => ({name,b64}))))
    }
    sessionStorage.setItem(key, JSON.stringify({ ...text, stage, hasFiles: files.length > 0, fileSlot }))
    stagedKey = ''
    stagedFiles = files
    draftWarning.value = false
    if (!files.length || oldSlot !== fileSlot) sessionStorage.removeItem(key + oldSlot)
    sessionStorage.removeItem(key + ':text')
    codeRestorableText.value = null
  } catch {
    draftWarning.value = true
    try {
      if (stagedKey) sessionStorage.removeItem(stagedKey)
      sessionStorage.setItem(key + ':text', JSON.stringify(text))
    } catch {} // Even the small text-only snapshot may exceed the remaining quota.
  }
}
function loadDraftChoices(id) {
  offeredDraftId.value = id
  const key = draftKeyFor(id)
  try { codeRestorableDraft.value = JSON.parse(sessionStorage.getItem(key)) } catch {}
  try { codeRestorableText.value = JSON.parse(sessionStorage.getItem(key + ':text')) } catch {}
}
function listNewDrafts() {
  const drafts = new Map()
  try {
    const prefix = draftKeyFor('new@')
    for (const key of Object.keys(sessionStorage)) {
      if (!key.startsWith(prefix) || /:(files|next)$/.test(key)) continue
      const id = key.slice(draftPrefix.length).replace(/:text$/, '')
      const d = JSON.parse(sessionStorage.getItem(key))
      if (!d || !d.ts || (drafts.get(id)?.ts || 0) > d.ts) continue
      drafts.set(id, { id, name: d.name || '未命名作品', ts: d.ts })
    }
  } catch { emit('toast','无法列出全部草稿，请先保存当前内容','error') }
  availableDrafts.value = [...drafts.values()].sort((a, b) => b.ts - a.ts)
  if (availableDrafts.value.length) loadDraftChoices(availableDrafts.value[0].id)
}
function acceptDraftId() {
  if (!codeSourceSceneId.value && offeredDraftId.value) newDraftId = offeredDraftId.value
}
function ignoreDraft() {
  if (!offeredDraftId.value) return
  removeDraftData(draftKeyFor(offeredDraftId.value))
  offeredDraftId.value = ''
  codeRestorableDraft.value = codeRestorableText.value = null
  if (!codeSourceSceneId.value) listNewDrafts()
}
function restoreTextOnly() {
  const d = codeRestorableText.value
  if (!d || studio.state.busy || activeCodeReadReqId.value) return
  acceptDraftId()
  Object.assign(codeDraft, { id: d.id, name: d.name, html: d.html, manifest: d.manifest })
  codeRestorableText.value = null
  ++codeRevision
  codeDirty.value = draftWarning.value = true
  reloadCodePreview()
  emit('toast', '已恢复最新文字，请重新添加缺失的素材后保存', 'info')
}
function clearDraftFromSession(keyId) {
  removeDraftData(draftKeyFor(keyId || activeDraftId()))
  codeRestorableText.value = null
  stagedFiles = null
  draftWarning.value = false
  codeDirty.value = false
  codeRestorableDraft.value = null
}
async function restoreSessionDraft() {
  const d = codeRestorableDraft.value
  if (!d || studio.state.busy) return
  activeCodeReadReqId.value = ''
  let files
  try {
    files = d.hasFiles ? JSON.parse(sessionStorage.getItem(draftKeyFor(offeredDraftId.value || activeDraftId()) + (d.fileSlot === ':next' ? ':next' : ':files'))) : []
    if (!Array.isArray(files) || (d.hasFiles && !files.length)) throw Error()
  } catch { return emit('toast','草稿素材缺失，保留当前作品','error') }
  const html = await studio.open(d.html, {files,stage:d.stage})
  if (html === undefined) return
  unreadable.value = false
  acceptDraftId()
  codeDraft.id = d.id || codeDraft.id
  codeDraft.name = d.name || codeDraft.name
  codeDraft.html = html
  codeDraft.manifest = d.manifest || codeDraft.manifest
  ++codeRevision
  codeDirty.value = true
  codeRestorableDraft.value = null
  if (files.length) codeTab.value = 'assets'
  reloadCodePreview()
  emit('toast', '已恢复未保存的代码草稿', 'ok')
}
defineExpose({
  flushDraft() {
    if (codeDirty.value) saveDraftToSession()
    return !draftWarning.value && !pendingCodeRequest
  }
})
function onCodeEdit() {
  ++codeRevision
  codeDirty.value = true
  saveDraftToSession()
}
const backToLibrary = computed(() =>
  subView.value !== 'library' || sceneUrlOpen.value || !!props.importConflict || !!confirmDelSceneId.value
)
function goBack() {
  if (!backToLibrary.value) {
    if (codeDirty.value && draftWarning.value &&
        !window.confirm('代码工坊的草稿未能暂存。返回画廊会丢失未保存的改动，确定离开吗？')) return
    emit('exit-creator')
    return
  }
  switchSubView('library')
}
function switchSubView(next) {
  if (subView.value === 'code' && next !== 'code' && codeDirty.value) {
    saveDraftToSession()
    emit('toast', draftWarning.value ? '素材超出暂存空间，请返回工坊手动保存' : '代码工坊未保存改动已自动暂存，随时返回可恢复', 'info')
  }
  if (next === 'code' && codeDraft.html) {
    if (subView.value !== 'code' && studio.project.files.length) reloadCodePreview()
    subView.value = 'code'; return
  }
  if (next === 'library') {
    if (props.importConflict) emit('resolve-import-conflict', { token: props.importConflict.token, action: 'cancel' })
    sceneUrlOpen.value = false
    simPopoverOpen.value = false
    clearTimeout(confirmDelSceneTimer)
    confirmDelSceneId.value = ''
    subView.value = 'library'
  }
  else if (next === 'workbench') openWorkbench(selectedScene.value)
  else if (next === 'visual') openVisualCreator()
  else if (next === 'code') openCodeWorkshop(null)
}

const personalScenes = computed(() => props.scenes.filter(s => s.builtin === false))
const protectOpenScene = computed(() => props.importConflict?.sceneId === codeSourceSceneId.value &&
  (codeDirty.value || !!pendingCodeRequest))
watch(() => props.importedForEdit, async event => {
  if (event?.refreshOnly && (event.id !== codeSourceSceneId.value || subView.value !== 'code')) return
  if (event?.id === codeSourceSceneId.value) unreadable.value = true
  await nextTick()
  const scene = personalScenes.value.find(s => s.id === event?.id)
  if (scene) openCodeWorkshop(scene)
})
function openCodeWorkshop(target, example=false) {
  if (target && target.builtin !== false) return
  if (codeDirty.value) {
    if (!window.confirm('当前作品还没保存，确定切换作品吗？')) return
    saveDraftToSession()
    if (draftWarning.value) return emit('toast','草稿未完整暂存，请先保存当前作品','error')
  }
  pendingCodeRequest = ''
  ++codeRevision
  activeCodeReadReqId.value = ''
  codeError.value = ''
  hw.clearCode()
  studio.clear()
  unreadable.value = false
  stagedFiles = null
  draftWarning.value = false
  codeDraft.html = codeDraft.manifest = codeSrcdoc.value = ''
  stageExpanded.value = false
  subView.value = 'code'
  codeTab.value = 'html'
  codeDirty.value = false
  codeRestorableDraft.value = null
  codeRestorableText.value = null
  availableDrafts.value = []
  offeredDraftId.value = ''
  if (target) {
    selectedId.value = target.id
    codeSourceSceneId.value = target.id
    codeDraft.id = target.id
    codeDraft.name = target.name
    codeDraft.manifest = JSON.stringify({
      schema: 'ccwall-scene/v1',
      id: codeDraft.id,
      name: codeDraft.name,
      author: '代码工坊',
      version: '1.0.0',
      description: target.description || '自定义 HTML5 互动壁纸',
      entry: 'index.html',
      features: target.features || ['pointer'],
      tags: ['代码创作'],
      properties: target.properties || []
    }, null, 2)
    const reqId = 'code-' + (++codeReadSeq)
    activeCodeReadReqId.value = reqId
    emit('read-code', { sceneId: target.id, reqId })
    loadDraftChoices(target.id)
  } else {
    codeSourceSceneId.value = ''
    codeDraft.id = 'my-scene-' + crypto.randomUUID().slice(0, 12)
    const extra = extraCodeTemplate(example)
    codeDraft.name = extra?.manifest.name || (example === 'audioSpectrum' ? '声波潮汐' : example === 'hardware' ? '本机性能观察台' : example ? '星光随行' : '未命名作品')
    const meta = extra?.manifest || (example === 'audioSpectrum' ? JSON.parse(audioExampleManifest) : example === 'hardware' ? JSON.parse(hardwareExampleManifest) : example ? JSON.parse(exampleManifest) : {schema:'ccwall-scene/v1',entry:'index.html',version:'1.0.0',properties:[],community:JSON.parse(exampleManifest).community})
    codeDraft.manifest = JSON.stringify({...meta,id:codeDraft.id,name:codeDraft.name},null,2)
    codeDraft.html = extra?.html || (example === 'audioSpectrum' ? audioExampleHtml : example === 'hardware' ? hardwareExampleHtml : example ? exampleHtml : '<!doctype html>\n<html lang="zh-CN">\n<head>\n<meta charset="utf-8">\n<style>body{margin:0;background:#142736;color:white}</style>\n</head>\n<body>\n  <!-- 在这里开始创作 -->\n</body>\n</html>')
    newDraftId = 'new@' + crypto.randomUUID()
    listNewDrafts()
    codeSrcdoc.value = hw.prepareCodeDocument(codeDraft.html, injectHardwarePreview)
  }
}

function reloadCodePreview() {
  codeError.value = ''
  try {
    studio.resetPlayer()
    codeSrcdoc.value = hw.prepareCodeDocument(studio.pack(), injectHardwarePreview)
  } catch (err) { codeError.value = err.message }
}
function onCodeIframeLoad(e) {
  hw.loadCode(e)
  studio.command('status')
  pushCodeState()
}

function onCodeTabKey(e, field) {
  if ((e.ctrlKey || e.metaKey) && e.key.toLowerCase() === 's') {
    e.preventDefault()
    if (e.shiftKey) saveCodeScene(false)
    else reloadCodePreview()
    return
  }
  if (e.key !== 'Tab') return
  e.preventDefault()
  const el = e.target
  const start = el.selectionStart
  const end = el.selectionEnd
  const val = codeDraft[field] || ''
  codeDraft[field] = val.slice(0, start) + '  ' + val.slice(end)
  onCodeEdit()
  nextTick(() => { el.selectionStart = el.selectionEnd = start + 2 })
}

function saveCodeScene(applyAfter = false) {
  if (pendingCodeRequest) return emit('toast', '这份作品正在保存，请稍后再试', 'info')
  if (unreadable.value) return emit('toast','作品未完整读入，请新建或重新选择作品','error')
  if (studio.state.busy || activeCodeReadReqId.value) return emit('toast','请等待作品和素材加载完成','info')
  let html
  try { html = studio.pack() } catch (err) { return emit('toast',err.message,'error') }
  let meta = {
    schema: 'ccwall-scene/v1',
    id: codeDraft.id || 'my-code-scene',
    name: codeDraft.name || '自定义互动壁纸',
    author: '代码工坊',
    version: '1.0.0',
    description: 'HTML5 / Canvas 代码工坊创作',
    entry: 'index.html',
    features: ['pointer', 'time', 'weather'],
    tags: ['代码创作'],
    properties: []
  }
  try {
    const parsed = JSON.parse(codeDraft.manifest || '{}')
    if (!parsed || typeof parsed !== 'object' || Array.isArray(parsed)) {
      emit('toast', 'scene.json 必须是 JSON 对象', 'error'); return
    }
    meta = { ...meta, ...parsed, id: codeDraft.id || parsed.id, name: codeDraft.name || parsed.name }
  } catch (err) {
    emit('toast', 'scene.json 格式有误，请检查 JSON 语法', 'error')
    return
  }
  const err = validateCodeSceneManifest(meta)
  if (err) return emit('toast', err, 'error')
  const id = String(meta.id || '').trim()
  if (!id || !codeDraft.html.trim() || activeCodeReadReqId.value) return emit('toast','请填写目录 ID 和 HTML 内容','error')
  if (props.scenes.some(s => s.id.toLowerCase() === id.toLowerCase() && (s.builtin || s.id !== codeSourceSceneId.value)))
    return emit('toast','此目录 ID 已被占用，请换一个','error')
  const reqId = 'code-save-' + Date.now() + '-' + (++codeSaveSerial)
  const revision = codeRevision
  pendingCodeRequest = reqId
  emit('save-scene', {
    reqId,
    onResult: ev => finishCodeSave(ev, id, revision),
    scene: meta,
    html,
    sourceSceneId: codeSourceSceneId.value || '',
    applyAfter: !!applyAfter
  })
}

function copySdkDoc() {
  if (!navigator.clipboard?.writeText) return emit('toast','请选中文档手动复制','info')
  if (navigator.clipboard && navigator.clipboard.writeText) {
    navigator.clipboard.writeText(FULL_SDK_DOC).then(() => emit('toast', '已复制 ccwall-scene/v1 SDK 文档到剪贴板', 'ok')).catch(() => emit('toast', '复制失败', 'error'))
  }
}

function featureLabel(f) {
  if (f === 'pointer') return '点击交互'
  if (f === 'time') return '昼夜时间'
  if (f === 'weather') return '天气效果'
  if (f === 'audio') return '环境音效'
  if (f === 'audioSpectrum') return '系统播放频谱 · 需授权'
  if (f === 'hardware') return '硬件监控 · 需授权'
  return f
}

watch(() => props.pickedMedia, (m) => {
  if (!m || !m.url) return
  visual.bgPath = m.path || ''
  visual.bgUrl = m.url
  visual.bgIsVideo = !!m.isVideo
  if (subView.value === 'visual') pushVisualProps()
})
watch(() => props.sceneCode, async (sc) => {
  if (!activeCodeReadReqId.value || sc?.reqId !== activeCodeReadReqId.value || sc.sceneId !== codeSourceSceneId.value) return
  if (!sc.html || codeDirty.value) {
    activeCodeReadReqId.value = ''
    if (!sc.html) { unreadable.value = true; emit('toast',sc.error || '读取作品失败，已阻止覆盖，请重新选择作品','error') }
    return
  }
  const html = await studio.open(sc.html)
  if (sc.reqId !== activeCodeReadReqId.value) return
  activeCodeReadReqId.value = ''
  if (html === undefined) {
    codeTab.value = 'assets'
    unreadable.value = true
    return
  }
  unreadable.value = false
  codeDraft.html = html
  if (studio.project.files.length) codeTab.value = 'assets'
  if (sc.manifest) {
    try {
      const m = JSON.parse(sc.manifest.replace(/^\uFEFF/, ''))
      if (!m || typeof m !== 'object' || Array.isArray(m)) throw Error('invalid manifest')
      m.id = codeDraft.id
      m.name = codeDraft.name
      codeDraft.manifest = JSON.stringify(m, null, 2)
    } catch {
      unreadable.value = true
      codeDraft.manifest = sc.manifest
      codeError.value = '作品清单格式有误，已阻止覆盖，请修复后重新读取'
      emit('toast',codeError.value,'error')
      return
    }
  }
  codeError.value = ''
  codeDirty.value = false
  reloadCodePreview()
})
function finishCodeSave(ev, id, revision) {
  if (!ev?.reqId || ev.reqId !== pendingCodeRequest) return
  pendingCodeRequest = ''
  if (ev.ok === false || !ev.sceneId || codeDraft.id.trim() !== id) return
  const previous = activeDraftId()
  if (revision === codeRevision) {
    clearDraftFromSession(previous)
    codeDraft.id = ev.sceneId
    codeSourceSceneId.value = ev.sceneId
    return
  }
  // Saved an older revision. Keep the newer edits dirty, including after
  // the first save assigns a new scene ID to a previously untitled draft.
  if (previous !== ev.sceneId) {
    codeSourceSceneId.value = ev.sceneId
    codeDraft.id = ev.sceneId
    stagedFiles = null
    saveDraftToSession()
    if (!draftWarning.value) removeDraftData(draftKeyFor(previous))
  }
}
watch(() => props.scenes, (arr) => {
  if (arr && arr.length && !arr.some((x) => x.id === selectedId.value)) {
    selectedId.value = arr[0].id
  }
  if (subView.value === 'workbench' && selectedScene.value && !Object.keys(propValues).length) {
    loadSceneProps(selectedScene.value)
  }
}, { immediate: true })
watch(() => props.focusSceneId, (id) => {
  if (!id) return
  const hit = props.scenes.find((s) => s.id === id)
  if (hit) openWorkbench(hit)
  emit('clear-focus')
}, { immediate: true })
watch(() => props.sceneFps, () => {
  if (subView.value === 'workbench') {
    if (pondActive.value) postToFrame(wbIframe,{type:'state',paused:false,muted:!!previewMuted.value,volume:previewMuted.value?0:45,targetFps:props.sceneFps||30})
    else pushWorkbenchState()
  } else if (subView.value === 'visual') pushVisualProps()
  else if (subView.value === 'code') pushCodeState()
})
// Fix live weather desync between Workbench pill and Koi/Cat/Zen scene canvas!
watch(() => props.weather, () => {
  if (!simMode.value && (subView.value === 'workbench' || subView.value === 'visual' || subView.value === 'code')) {
    pushEnvSim()
  }
}, { deep: true })
watch(visual, () => {
  if (subView.value === 'visual') pushVisualProps()
}, { deep: true })
const hw = useHardwareAccess({ props, emit, subView, selectedScene, wbIframe, codeIframe,
  codeDraft, codeSourceSceneId, screenIndex, postToFrame })
function sandboxForScene(sc) {
  // srcdoc or unknown origins must never gain trusted UI access.
  try {
    const o = new URL(sc?.previewUrl || '', location.href).origin
    if (sc?.previewUrl && o !== location.origin && ['https://scenes.ccwall.local','https://userscenes.ccwall.local'].includes(o))
      return 'allow-scripts allow-same-origin'
  } catch {}
  return 'allow-scripts'
}
</script>

<template>
  <div class="creator-root"
    :data-gl-creator-preview="creatorLayout?.preview" :data-gl-creator-toolbar="creatorLayout?.toolbar"
    :data-gl-creator-density="creatorLayout?.density" :data-gl-creator-cards="creatorLayout?.libraryCards"
    :data-gl-creator-search="creatorLayout?.search" :style="creatorLayoutStyle">
    <header class="main-head creator-head">
      <div class="creator-head-left">
        <button type="button" class="btn sm ghost cs-back-btn" data-tour="studio-back" @click="goBack">
          <ArrowBackOutline class="ico" /><span>{{ backToLibrary ? '返回互动壁纸库' : '返回画廊' }}</span>
        </button>
        <div class="cs-title-group">
          <div class="eyebrow">CREATOR STUDIO</div>
          <h1 class="head-title">创造模式</h1>
        </div>
        <div class="seg cs-sub-seg">
          <button data-tour="studio-library" :class="{ on: subView === 'library' }" @click="switchSubView('library')">互动壁纸库</button>
          <button data-tour="studio-workbench" :class="{ on: subView === 'workbench' }" @click="switchSubView('workbench')">试玩工坊</button>
          <button data-tour="studio-visual" :class="{ on: subView === 'visual' }" @click="switchSubView('visual')">零代码创作</button>
          <button data-tour="studio-code" :class="{ on: subView === 'code' }" @click="switchSubView('code')">代码工坊<span v-if="codeDirty" class="cs-dirty-dot" title="有未保存改动"></span></button>
        </div>
        <div v-if="creatorLayout?.search==='header' && subView==='library'" class="cs-library-search-head">
          <label class="cs-local-search"><SearchOutline class="ico" aria-hidden="true"/>
          <input v-model="libraryQuery" type="search" data-gl-creator-search maxlength="80" aria-label="查找互动壁纸" placeholder="查找互动壁纸…" @keydown.esc.stop="libraryQuery=''"/>
          <small>{{ visibleScenes.length }}/{{ scenes.length }}</small>
        </label>
        </div>
      </div>
      <div class="head-right creator-head-right">
        <div class="cs-compact-ctrl" title="开启后可在桌面上直接点击互动壁纸">
          <span class="cs-dot" :class="{ on: sceneInteractive }"></span>
          <span class="cs-ctrl-lbl">穿透交互</span>
          <div class="switch" :class="{ on: sceneInteractive }" @click="emit('toggle-interactive', !sceneInteractive)"></div>
        </div>
        <div class="cs-compact-ctrl">
          <SpeedometerOutline class="ico" />
          <div class="cs-mini-pills">
            <button :class="{ on: sceneFps <= 30 }" @click="emit('set-scene-fps', 30)">30fps</button>
            <button :class="{ on: sceneFps > 30 }" @click="emit('set-scene-fps', 60)">60fps</button>
          </div>
        </div>
        <button v-if="creatorLayout && stageExpanded && (hw.preview.granted || hw.preview.status==='pending')" class="btn sm ghost" data-testid="v2-preview-revoke" @click="hw.userRevokePreview($event)">撤回预览硬件</button>
        <button v-if="creatorLayout && stageExpanded && (hw.audio.preview.granted || hw.audio.preview.status==='pending')" class="btn sm ghost" data-testid="v2-audio-preview-revoke" @click="hw.audio.userRevokePreview($event)">撤回预览频谱</button>
        <button v-if="hw.globalCount" class="btn sm ghost" data-testid="revoke-all-header" title="撤回本次会话全部硬件授权" @click="hw.revokeAll($event)">撤回硬件授权 · {{ hw.globalCount }}</button>
        <button v-if="hw.audio.globalCount" class="btn sm ghost" data-testid="audio-revoke-all-header" title="撤回本次会话全部音频频谱授权" @click="hw.audio.revokeAll($event)">撤回频谱授权 · {{ hw.audio.globalCount }}</button>
        <button data-tour="studio-import" class="btn sm" @click="emit('import-scene')"><CloudDownloadOutline class="ico" />导入</button>
        <button class="btn sm" @click="sceneUrlOpen = !sceneUrlOpen"><LinkOutline class="ico" />链接导入</button>
      </div>
    </header>

    <div v-if="importConflict" class="cs-conflict-bar">
      <div class="cs-conflict-txt">
        <strong>发现同名作品 ID：{{ importConflict.sceneId }}</strong>
        <span v-if="protectOpenScene">这份作品还没保存。请另存为副本，或取消导入并保存修改。</span>
        <span v-else>「{{ importConflict.name }}」已存在，可另存为新副本避免覆盖旧作品：</span>
      </div>
      <div class="cs-conflict-acts">
        <input v-model="conflictNewId" class="text-input" style="width:160px;height:30px" placeholder="新作品 ID" />
        <button class="btn sm primary" @click="emit('resolve-import-conflict', { token: importConflict.token, action: 'save_as', newId: conflictNewId })">另存为副本</button>
        <button class="btn sm" :disabled="protectOpenScene" @click="emit('resolve-import-conflict', { token: importConflict.token, action: 'overwrite' })">覆盖旧作品</button>
        <button class="btn sm ghost" @click="emit('resolve-import-conflict', { token: importConflict.token, action: 'cancel' })">取消</button>
      </div>
    </div>

    <div v-if="sceneUrlOpen" class="url-import-bar" style="margin: 0 24px 8px">
      <input v-model="sceneUrlInput" class="text-input" style="flex:1" placeholder="粘贴 HTTPS 互动壁纸包链接（.ccwall-scene.zip 或单文件 .html）" @keydown.enter="submitSceneImportUrl" />
      <button class="btn sm primary" @click="submitSceneImportUrl">立即导入</button>
      <button class="btn sm ghost" @click="sceneUrlOpen = false">取消</button>
    </div>

    <!-- 1. 互动壁纸库 -->
    <div v-if="subView === 'library'" ref="libraryScroll" class="scroll creator-scroll">
      <div v-if="creatorLayout?.search==='inline'" class="cs-library-search-inline">
        <div><b>互动作品库</b><small>本地搜索 · 不联网</small></div>
        <label class="cs-local-search"><SearchOutline class="ico" aria-hidden="true"/>
          <input v-model="libraryQuery" type="search" data-gl-creator-search maxlength="80" aria-label="查找互动壁纸" placeholder="查找互动壁纸…" @keydown.esc.stop="libraryQuery=''"/>
          <small>{{ visibleScenes.length }}/{{ scenes.length }}</small>
        </label>
      </div>
      <div v-if="creatorLayout && !visibleScenes.length" class="cs-empty-search" role="status">未找到符合条件的互动壁纸。<button class="btn sm ghost" @click="libraryQuery=''">清除搜索</button></div>
      <div class="cs-cards">
        <article
          v-for="sc in visibleScenes"
          :key="sc.id"
          class="cs-card"
          :class="{ active: activeSceneId === sc.id, flagship: isFlagship(sc) }"
        >
          <div class="cs-card-stage" @click="openWorkbench(sc)">
            <img v-if="sc.thumbUrl" :src="sc.thumbUrl" :alt="sc.name" class="cs-cover-img" draggable="false" />
            <div v-else class="cs-card-art" :class="'art-' + sc.id">
              <WaterOutline v-if="sc.id === 'koi-pond'" class="cs-big-ico" />
              <SunnyOutline v-else-if="sc.id === 'aurora-clock'" class="cs-big-ico" />
              <SparklesOutline v-else class="cs-big-ico" />
              <strong>{{ sc.name }}</strong>
            </div>
            <div class="cs-cover-scrim"></div>
            <div class="cs-card-badge-row">
              <span v-if="isFlagship(sc)" class="cs-flagship-tag"><SparklesOutline class="ico" />旗舰原创</span>
              <span v-else-if="sc.builtin" class="cs-builtin-tag">官方内置</span>
              <span v-else class="cs-custom-tag">本地创作</span>
              <span v-if="activeSceneId === sc.id" class="cs-active-tag">桌面运行中</span>
            </div>
            <div class="cs-cover-actions" @click.stop>
              <button class="btn sm primary" @click="emit('apply-scene', { sceneId: sc.id, props: sc.savedProps || {}, monitor: -1 })">
                <CheckmarkOutline class="ico" />设为桌面
              </button>
              <button class="btn sm cs-glass-btn" @click="openWorkbench(sc)"><PlayOutline class="ico" />进入试玩</button>
            </div>
          </div>

          <div class="cs-card-body">
            <div class="cs-card-head">
              <h3>{{ sc.name }}</h3>
              <div v-if="sc.builtin === false" class="cs-card-tools">
                <button class="mini-btn" title="在代码工坊中编辑" @click="openCodeWorkshop(sc)"><CodeSlashOutline class="ico" /></button>
                <button class="mini-btn" title="导出完整互动壁纸包 (.ccwall-scene.zip / .html)" @click="emit('export-scene', sc.id)"><DownloadOutline class="ico" /></button>
                <button class="mini-btn" title="打开场景目录" @click="emit('open-dir', sc.id)"><FolderOpenOutline class="ico" /></button>
                <button v-if="!sc.builtin" class="mini-btn" :class="{ 'confirm-del': confirmDelSceneId === sc.id }" :title="confirmDelSceneId === sc.id ? '再次点击确认删除' : '删除互动壁纸'" @click="requestDeleteScene(sc.id)">
                  <span v-if="confirmDelSceneId === sc.id">确认？</span>
                  <TrashOutline v-else class="ico" />
                </button>
              </div>
            </div>
            <p class="cs-card-desc">{{ sc.description }}</p>
            <div class="cs-tag-row">
              <span v-for="tg in cardTags(sc)" :key="tg" class="cs-tag-pill">{{ tg }}</span>
            </div>
          </div>
        </article>
      </div>

      <div class="cs-drop-hint">
        支持将外部 .html 或含 scene.json 的互动壁纸目录直接拖入窗口，自动封装为标准 ccwall-scene/v1 互动壁纸。
      </div>
      <div class="cs-capsule-spacer" aria-hidden="true"></div>
    </div>

    <!-- 2. 实时工坊与试玩舞台 -->
    <div v-else-if="subView === 'workbench' && selectedScene" class="cs-workbench">
      <div class="cs-wb-grid" :class="{ 'is-stage-only': stageExpanded }">
        <div class="cs-stage-shell">
          <div class="cs-stage-bar">
            <span class="cs-stage-hint">试玩舞台 · 点击画面交互，{{ creatorLayout ? '检查器参数即时生效' : '右侧参数即时生效' }}</span>
            <div class="cs-stage-tools">
              <div class="cs-mini-pills">
                <button :class="{ on: previewAspect === 'fill' }" @click="previewAspect = 'fill'">铺满</button>
                <button :class="{ on: previewAspect === 'native' }" @click="previewAspect = 'native'">原比例</button>
                <button :class="{ on: previewAspect === '16:9' }" @click="previewAspect = '16:9'">固定 16:9</button>
              </div>
              <button class="btn sm ghost" :title="previewMuted ? '开启预览音效' : '预览静音'" @click="togglePreviewMute">
                <VolumeMuteOutline v-if="previewMuted" class="ico" /><VolumeHighOutline v-else class="ico" />
              </button>
              <div v-if="selectedScene.id !== 'koi-pond' || !selectedScene.builtin" ref="simAnchorEl" class="cs-sim-anchor">
                <button class="cs-sim-trigger" :class="{ open: simPopoverOpen, sim: simMode }" @click="simPopoverOpen = !simPopoverOpen">
                  <SunnyOutline class="ico" />
                  <span>{{ simSummaryLabel }}</span>
                  <ChevronDownOutline class="ico chev" />
                </button>
                <div v-if="simPopoverOpen" class="cs-sim-popover" @click.stop>
                  <div class="cs-pop-row">
                    <span class="cs-sim-lbl">环境模式</span>
                    <div class="seg">
                      <button :class="{ on: !simMode }" @click="simMode = false; pushEnvSim()">本机时间</button>
                      <button :class="{ on: simMode }" @click="simMode = true; pushEnvSim()">手动模拟</button>
                    </div>
                  </div>
                  <div class="cs-pop-row">
                    <span class="cs-sim-lbl">模拟范围</span>
                    <div class="seg">
                      <button :class="{ on: simScope === 'scene' }" @click="simScope = 'scene'">仅本场景临时</button>
                      <button :class="{ on: simScope === 'studio' }" @click="simScope = 'studio'">整个工坊</button>
                    </div>
                  </div>
                  <div class="cs-pop-row">
                    <span class="cs-sim-lbl">同步到桌面壁纸</span>
                    <div class="switch" :class="{ on: simSyncDesktop }" @click="toggleSimSyncDesktop"></div>
                  </div>
                  <div class="cs-pop-row col">
                    <div class="cs-pop-head">
                      <span class="cs-sim-lbl">昼夜时刻</span>
                      <span class="cs-pop-val">{{ formatHour(simHour) }}</span>
                    </div>
                    <input type="range" min="0" max="23.75" step="0.25" v-model.number="simHour" :style="fillStyle(simHour, 0, 23.75)" @input="simMode = true; pushEnvSim()" />
                    <div class="cs-mini-pills">
                      <button v-for="tp in TIME_PRESETS" :key="tp.label" :class="{ on: simMode && Math.abs(simHour - tp.hour) < 0.6 }" @click="setTimePreset(tp.hour)">{{ tp.label }}</button>
                    </div>
                  </div>
                  <div class="cs-pop-row col">
                    <span class="cs-sim-lbl">天气氛围</span>
                    <div class="cs-mini-pills">
                      <button v-for="w in WEATHER_OPTIONS" :key="w.key" :class="{ on: simMode && simWeather === w.key }" @click="setWeatherSim(w.key)">{{ w.label }}</button>
                    </div>
                  </div>
                  <div class="cs-pop-row col">
                    <div class="cs-pop-head">
                      <span class="cs-sim-lbl">模拟气温</span>
                      <span class="cs-pop-val">{{ Math.round(simTemp) }}°C</span>
                    </div>
                    <input type="range" min="-15" max="35" step="1" v-model.number="simTemp" :style="fillStyle(simTemp, -15, 35)" @input="simMode = true; pushEnvSim()" />
                    <div class="cs-mini-pills">
                      <button :class="{ on: simMode && simTemp <= 0 }" @click="applyWinterFreezePreset">寒冬结冰 (-5°C)</button>
                      <button :class="{ on: simMode && simTemp >= 20 }" @click="simMode = true; simWeather = 'clear'; simTemp = 24; pushEnvSim()">暖阳融冰 (24°C)</button>
                    </div>
                  </div>
                </div>
              </div>
              <button class="btn sm ghost" @click="stageExpanded = !stageExpanded">
                <ExpandOutline class="ico" /><span>{{ stageExpanded ? '显示面板' : '全宽预览' }}</span>
              </button>
            </div>
          </div>
          <div class="cs-wb-stage" :class="{ 'is-aspect': previewAspect !== 'fill' }">
            <div class="cs-stage-frame" :style="stageFrameStyle">
              <img
                v-if="selectedScene.thumbUrl"
                :src="selectedScene.thumbUrl"
                :alt="selectedScene.name"
                class="cs-stage-poster"
                :class="{ hidden: wbLoaded }"
                draggable="false"
              />
              <div v-if="!wbLoaded" class="cs-stage-loading">正在加载互动场景…</div>
              <iframe
                ref="wbIframe" :key="selectedScene.id + '-' + hw.wbKey" allow="autoplay"
                class="cs-iframe"
                :class="{ ready: wbLoaded }"
                :src="selectedScene.previewUrl || undefined"
                :srcdoc="!selectedScene.previewUrl ? hw.workbenchSrcdoc : undefined"
                :sandbox="sandboxForScene(selectedScene)"
                @load="onWbIframeLoad"
              ></iframe>
            </div>
          </div>
        </div>

        <aside class="cs-wb-panel">
          <div class="cs-wb-head">
            <div>
              <h3>{{ selectedScene.name }}</h3>
              <span v-if="selectedScene.id === 'koi-pond'">本机时间 · 离线互动</span>
              <span v-else>{{ selectedScene.author }} · {{ (selectedScene.properties || []).length }} 项可调参数</span>
            </div>
            <button v-if="selectedScene.builtin === false" class="mini-btn" title="在代码工坊编辑" @click="openCodeWorkshop(selectedScene)"><CodeSlashOutline class="ico" /></button>
          </div>

          <div class="cs-wb-props">
            <label v-if="monitors.length>1" class="screen-choice">应用与调节范围
              <select aria-label="目标屏幕" :value="targetDevice" @change="selectScreen($event.target.value)">
                <option value="">全部屏幕</option>
                <option v-for="m in monitors" :key="m.device || m.index" :value="m.device || String(m.index)">屏幕 {{m.index+1}}{{m.primary?' · 主屏':''}} {{m.name}}</option>
              </select>
            </label>
            <HardwareAccessPanel :preview="hw.preview" :declared="hw.previewDeclared" :ready="hw.previewReady" :notice="hw.previewNotice"
              :desktop="true" :desktop-declared="hw.desktopDeclared" :desktop-rows="hw.desktopRows" :desktop-scope="hw.desktopScope"
              :desktop-can-grant="hw.desktopCanGrant" :desktop-can-revoke="hw.desktopCanRevoke" :desktop-pending="hw.desktopPending" :desktop-reason="hw.desktopReason" :global-count="hw.globalCount"
              @grant="hw.grantPreview" @deny="hw.denyPreview" @revoke="hw.userRevokePreview" @desktop-grant="hw.grantDesktop"
              @desktop-deny="hw.denyDesktop" @desktop-revoke="hw.revokeDesktop" @revoke-all="hw.revokeAll" />
            <AudioAccessPanel :access="hw.audio" desktop />
            <SceneControls v-if="controlPages.length" :pages="controlPages" @edit="postToFrame(wbIframe,$event)">
              <div v-if="selectedScene.builtin && selectedScene.id==='koi-pond'" class="seg" style="display:flex;flex-wrap:wrap;margin:8px 0;justify-content:space-evenly">
                <button :class="{on:!previewMuted}" @click="togglePreviewMute">试玩声音 · {{ previewMuted?'关':'开' }}</button>
                <button :class="{on:!appMuted && appVolume>0}" @click="emit('desktop-sound')">桌面声音 · {{ appMuted || !appVolume?'关':appVolume+'%' }}</button>
              </div>
            </SceneControls>
            <div v-if="!controlPages.length && propertyGroups.length>1" class="seg" style="flex-wrap:wrap;flex:none">
              <button v-for="g in propertyGroups" :key="g" :class="{on:g===(groupName||propertyGroups[0])}" @click="groupName=g">{{ g }}</button>
            </div>
            <div v-for="p in (controlPages.length ? [] : visibleFields)" :key="p.key" class="field">
              <template v-if="p.type === 'slider' || p.type === 'range'">
                <label>{{ p.label }}</label>
                <div class="range-row">
                  <input
                    type="range"
                    :min="p.min ?? 0"
                    :max="p.max ?? 100"
                    :step="p.step ?? 1"
                    :value="propValues[p.key]"
                    :style="fillStyle(propValues[p.key], p.min ?? 0, p.max ?? 100)"
                    @input="onPropChange(p.key, Number($event.target.value))"
                  />
                  <span>{{ propValues[p.key] }}</span>
                </div>
              </template>
              <template v-else-if="p.type === 'toggle' || p.type === 'bool'">
                <div class="row" style="padding: 4px 0">
                  <div class="lbl"><b>{{ p.label }}</b></div>
                  <div class="switch" :class="{ on: !!propValues[p.key] }" @click="onPropChange(p.key, !propValues[p.key])"></div>
                </div>
              </template>
              <template v-else-if="p.type === 'color'">
                <div class="row" style="padding: 4px 0">
                  <div class="lbl"><b>{{ p.label }}</b><span>{{ propValues[p.key] }}</span></div>
                  <input type="color" class="cs-color-input" :value="propValues[p.key]" @input="onPropChange(p.key, $event.target.value)" />
                </div>
              </template>
              <template v-else-if="isZen && p.key === 'readingClip'">
                <label>{{ propValues.readingClip ? '已使用本地录音' : '诗歌朗读' }}</label>
                <div class="row" style="flex-wrap:wrap;gap:6px">
                  <input id="zen-clip-file" type="file" hidden accept=".mp3,.wav,.ogg" @change="pickZenClip" />
                  <button class="btn sm ghost" @click="$event.currentTarget.parentElement.querySelector('input').click()">{{ propValues.readingClip ? '更换录音' : '导入录音' }}</button>
                  <button v-if="propValues.readingClip" class="btn sm ghost" @click="setZenClip('')">移除录音</button>
                  <button class="btn sm primary" @click="listenZen">{{ zenReadingActive ? '停止试听' : previewMuted ? '开启试玩声音并试听' : '试听朗读' }}</button>
                </div>
                <div v-if="zenReadingStatus" class="hint" role="status">{{ zenReadingStatus }}</div>
                <div class="hint">MP3、WAV 或 OGG，最多 255 KB、60 秒。录音仅保存在本机。</div>
              </template>
              <template v-else-if="p.type === 'text' || p.type === 'string'">
                <label>{{ p.label }}</label>
                <input
                  type="text"
                  class="text-input"
                  :value="propValues[p.key]"
                  @input="onPropChange(p.key, $event.target.value)"
                />
              </template>
              <template v-else-if="p.type === 'select'">
                <label>{{ p.label }}</label>
                <div class="cs-mini-pills wrap">
                  <button
                    v-for="opt in (p.options || [])"
                    :key="optValue(opt)"
                    :class="{ on: propValues[p.key] === optValue(opt) }"
                    @click="onPropChange(p.key, optValue(opt))"
                  >{{ optLabel(opt) }}</button>
                </div>
              </template>
            </div>
            <div v-if="pondActive && !controlPages.length" class="hint" role="status">
              <template v-if="controlTimeout">设置暂未就绪 <button class="btn sm" @click="requestControls()">重新获取</button></template>
              <template v-else>正在读取池塘设置…</template>
            </div>
            <div v-else-if="!controlPages.length && !(selectedScene.properties || []).length" class="hint">这款壁纸没有提供可调参数。</div>
          </div>

          <div class="cs-wb-foot">
            <button class="btn sm" @click="resetWorkbenchProps"><RefreshOutline class="ico" />恢复默认</button>
            <button class="btn sm primary" @click="applySelectedToDesktop"><CheckmarkOutline class="ico" />设为桌面壁纸</button>
          </div>
        </aside>
      </div>
    </div>

    <!-- 3. 路线 A：零代码「底图 + 互动特效」可视化创作 -->
    <div v-else-if="subView === 'visual'" class="cs-workbench">
      <div class="cs-wb-grid" :class="{ 'is-stage-only': stageExpanded }">
        <div class="cs-stage-shell">
          <div class="cs-stage-bar">
            <span class="cs-stage-hint">零代码特效实时预览 · 点击起涟漪 · 移动触发流光与视差</span>
            <div class="cs-stage-tools">
              <div class="cs-mini-pills">
                <button :class="{ on: previewAspect === 'fill' }" @click="previewAspect = 'fill'">铺满</button>
                <button :class="{ on: previewAspect === 'native' }" @click="previewAspect = 'native'">原比例</button>
                <button :class="{ on: previewAspect === '16:9' }" @click="previewAspect = '16:9'">固定 16:9</button>
              </div>
              <button class="btn sm ghost" @click="stageExpanded = !stageExpanded">
                <ExpandOutline class="ico" /><span>{{ stageExpanded ? '显示面板' : '全宽预览' }}</span>
              </button>
            </div>
          </div>
          <div class="cs-wb-stage" :class="{ 'is-aspect': previewAspect === '16:9' }">
            <div class="cs-stage-frame">
              <iframe
                ref="visIframe"
                class="cs-iframe"
                :srcdoc="visualSrcdoc"
                sandbox="allow-scripts allow-same-origin"
                @load="pushVisualProps"
              ></iframe>
            </div>
          </div>
        </div>
        <aside class="cs-wb-panel">
          <div class="cs-wb-head">
            <div>
              <h3>零代码互动特效创作</h3>
              <span>底图 + 互动特效，一键封装为标准互动壁纸</span>
            </div>
          </div>
          <div class="cs-wb-props">
            <div class="field">
              <label>作品名称</label>
              <input v-model="visual.name" class="text-input" placeholder="输入互动壁纸名称…" />
            </div>
            <div class="field">
              <label>自定义底图 / 视频</label>
              <div style="display:flex;gap:6px">
                <button class="btn sm" style="flex:1" @click="emit('pick-media')"><FolderOpenOutline class="ico" />选择本地图片/视频</button>
                <button v-if="visual.bgUrl" class="btn sm ghost" @click="visual.bgPath = ''; visual.bgUrl = ''; visual.bgIsVideo = false">清空</button>
              </div>
              <div v-if="visual.bgUrl" class="cs-picked-bg">
                <img v-if="!visual.bgIsVideo" :src="visual.bgUrl" alt="" class="cs-picked-thumb" />
                <div v-else class="cs-picked-thumb cs-picked-vid">VIDEO</div>
                <div class="cs-picked-meta">
                  <b>{{ visual.bgPath ? visual.bgPath.split(/[\\/]/).pop() : '已选在线底图' }}</b>
                  <span>{{ visual.bgIsVideo ? '已绑定本地视频底图' : '已绑定底图 · 实时预览中' }}</span>
                </div>
              </div>
              <div v-if="library.length" class="cs-lib-strip">
                <button v-for="(it, idx) in library.slice(0, 6)" :key="it.id" class="cs-lib-chip" @click="useLibraryBg(it)">
                  <img v-if="thumbSrc(it)" :src="thumbSrc(it)" class="cs-lib-thumb" alt="" />
                  <span class="cs-lib-name">{{ friendlyMediaTitle(it, idx) }}</span>
                </button>
              </div>
            </div>
            <div class="row" style="padding: 4px 0">
              <div class="lbl"><b>点击水波涟漪</b></div>
              <div class="switch" :class="{ on: visual.clickRipple }" @click="visual.clickRipple = !visual.clickRipple"></div>
            </div>
            <div class="row" style="padding: 4px 0">
              <div class="lbl"><b>鼠标流光粒子</b></div>
              <div class="switch" :class="{ on: visual.cursorTrail }" @click="visual.cursorTrail = !visual.cursorTrail"></div>
            </div>
            <div class="row" style="padding: 4px 0">
              <div class="lbl"><b>悬浮时钟与天气</b></div>
              <div class="switch" :class="{ on: visual.showClock }" @click="visual.showClock = !visual.showClock"></div>
            </div>
            <div class="field">
              <label>氛围粒子</label>
              <div class="cs-mini-pills wrap">
                <button v-for="(lbl, key) in PARTICLE_LABELS" :key="key" :class="{ on: visual.particleStyle === key }" @click="visual.particleStyle = key">{{ lbl }}</button>
              </div>
            </div>
            <div class="field">
              <label>粒子密度</label>
              <div class="range-row">
                <input type="range" min="10" max="120" step="5" v-model.number="visual.particleDensity" :style="fillStyle(visual.particleDensity, 10, 120)" />
                <span>{{ visual.particleDensity }}</span>
              </div>
            </div>
            <div class="field">
              <label>3D 鼠标微视差</label>
              <div class="range-row">
                <input type="range" min="0" max="36" step="2" v-model.number="visual.parallax" :style="fillStyle(visual.parallax, 0, 36)" />
                <span>{{ visual.parallax }}px</span>
              </div>
            </div>
            <div class="row" style="padding: 4px 0">
              <div class="lbl"><b>流光主色调</b><span>{{ visual.accentColor }}</span></div>
              <input type="color" class="cs-color-input" v-model="visual.accentColor" />
            </div>
          </div>
          <div class="cs-wb-foot">
            <button class="btn sm" @click="saveVisualScene(false)"><SaveOutline class="ico" />保存作品</button>
            <button class="btn sm primary" @click="saveVisualScene(true)"><CheckmarkOutline class="ico" />保存并设为桌面</button>
          </div>
        </aside>
      </div>
    </div>

    <!-- 4. 路线 B：HTML5 / Canvas / WebGL 代码工坊 -->
    <div v-else class="cs-workbench">
      <div class="cs-wb-grid cs-code-grid" :class="{ 'is-stage-only': stageExpanded }">
        <div class="cs-stage-shell">
          <div class="cs-stage-bar">
            <span class="cs-stage-hint">{{ studio.project.stage.model ? '模型预览 · 拖动旋转，滚轮缩放' : '个人作品预览 · 编辑后点热重载' }}</span>
            <div class="cs-stage-tools">
              <div class="cs-mini-pills">
                <button :class="{ on: previewAspect === 'fill' }" @click="previewAspect = 'fill'">铺满</button>
                <button :class="{ on: previewAspect === 'native' }" @click="previewAspect = 'native'">原比例</button>
                <button :class="{ on: previewAspect === '16:9' }" @click="previewAspect = '16:9'">固定 16:9</button>
              </div>
              <button class="btn sm ghost" :title="previewMuted ? '开启预览音效' : '预览静音'" @click="togglePreviewMute">
                <VolumeMuteOutline v-if="previewMuted" class="ico" /><VolumeHighOutline v-else class="ico" />
              </button>
              <button class="btn sm ghost" @click="stageExpanded = !stageExpanded">
                <ExpandOutline class="ico" /><span>{{ stageExpanded ? '显示代码' : '全宽预览' }}</span>
              </button>
            </div>
          </div>
          <div class="cs-wb-stage" :class="{ 'is-aspect': previewAspect === '16:9' }">
            <div class="cs-stage-frame">
              <iframe
                ref="codeIframe" :key="hw.codeKey"
                class="cs-iframe"
                :srcdoc="codeSrcdoc"
                sandbox="allow-scripts"
                @load="onCodeIframeLoad"
              ></iframe>
            </div>
          </div>
          <StudioTimeline :studio="studio" :fps="sceneFps" />
        </div>
        <aside class="cs-wb-panel cs-code-panel">
          <div class="workshop-files">
            <button class="btn sm" @click="openCodeWorkshop(null)">新建</button>
            <button class="btn sm primary" @click="emit('import-scene',true)">导入并编辑</button>
            <select class="text-input" aria-label="我的作品" :value="codeSourceSceneId" @change="openCodeWorkshop(personalScenes.find(s=>s.id===$event.target.value)); $event.target.value=codeSourceSceneId">
              <option value="" disabled>我的作品</option>
              <option v-for="s in personalScenes" :key="s.id" :value="s.id">{{ s.name }}</option>
            </select>
          </div>
          <div class="cs-wb-head">
            <div style="display:flex;gap:6px;flex:1;min-width:0">
              <input :disabled="!!activeCodeReadReqId || studio.state.busy" v-model="codeDraft.name" class="text-input" style="flex:1;min-width:0" placeholder="场景名称" @input="onCodeEdit" />
              <input :disabled="!!activeCodeReadReqId || studio.state.busy" v-model="codeDraft.id" class="text-input" style="width:124px;flex:none" placeholder="目录 ID" @input="onCodeEdit" />
            </div>
          </div>
          <div v-if="(codeRestorableDraft || codeRestorableText) && !codeDirty" class="cs-draft-banner">
            <select v-if="availableDrafts.length > 1" class="text-input" style="width:48%" aria-label="待恢复草稿" :value="offeredDraftId" @change="loadDraftChoices($event.target.value)">
              <option v-for="d in availableDrafts" :key="d.id" :value="d.id">{{ d.name }} · {{ new Date(d.ts).toLocaleString() }}</option>
            </select>
            <span v-else>{{ codeRestorableText ? '新素材未暂存，可单独找回文字' : '发现未保存的草稿' }}</span>
            <div style="display:flex;gap:6px;flex-wrap:wrap">
              <button v-if="codeRestorableDraft" class="btn sm primary" @click="restoreSessionDraft">{{ codeRestorableText ? '恢复上次完整草稿' : '恢复草稿' }}</button>
              <button v-if="codeRestorableText" :disabled="!!activeCodeReadReqId || studio.state.busy" class="btn sm primary" @click="restoreTextOnly">恢复最新文字</button>
              <button class="btn sm ghost" @click="ignoreDraft">忽略这份</button>
            </div>
          </div>
          <HardwareAccessPanel compact :preview="hw.preview" :declared="hw.previewDeclared" :ready="hw.previewReady" :notice="hw.previewNotice"
            :global-count="hw.globalCount" @grant="hw.grantPreview" @deny="hw.denyPreview" @revoke="hw.userRevokePreview" @revoke-all="hw.revokeAll" />
          <AudioAccessPanel :access="hw.audio" compact />
          <div class="seg" style="margin-bottom:8px">
            <button :class="{ on: codeTab === 'html' }" @click="codeTab = 'html'">index.html</button>
            <button :class="{ on: codeTab === 'manifest' }" @click="codeTab = 'manifest'">scene.json</button>
            <button :class="{ on: codeTab === 'assets' }" @click="codeTab = 'assets'">素材{{studio.project.files.length || ''}}</button>
            <button :class="{ on: codeTab === 'sdk' }" @click="codeTab = 'sdk'">开放协议</button>
          </div>
          <StudioAssets v-if="codeTab === 'assets'" :studio="studio" :disabled="!!activeCodeReadReqId || unreadable" />
          <textarea v-else-if="codeTab === 'html'" :disabled="!!activeCodeReadReqId || studio.state.busy" v-model="codeDraft.html" class="cs-code-area" spellcheck="false" @input="onCodeEdit" @keydown="onCodeTabKey($event, 'html')"></textarea>
          <textarea v-else-if="codeTab === 'manifest'" :disabled="!!activeCodeReadReqId || studio.state.busy" v-model="codeDraft.manifest" class="cs-code-area" spellcheck="false" @input="onCodeEdit" @keydown="onCodeTabKey($event, 'manifest')"></textarea>
          <div v-else class="cs-sdk-box">
            <pre class="spec-code" style="max-height:none;flex:1;white-space:pre-wrap;overflow-wrap:anywhere;line-height:1.75;user-select:text">{{ FULL_SDK_DOC }}</pre>
            <button class="btn sm" @click="openCodeWorkshop(null,true)">用独立示例新建作品</button>
            <button class="btn sm" style="margin-top:6px" data-testid="hardware-example" @click="openCodeWorkshop(null,'hardware')">新建硬件观察示例（默认关闭）</button>
            <button class="btn sm" style="margin-top:6px" data-testid="audio-example" @click="openCodeWorkshop(null,'audioSpectrum')">新建音频律动示例（默认关闭）</button>
            <button class="btn sm" style="margin-top:6px" data-testid="ripple-example" @click="openCodeWorkshop(null,'ripple-weave')">新建涟漪织线（指针与参数）</button>
            <button class="btn sm" style="margin-top:6px" data-testid="horizon-example" @click="openCodeWorkshop(null,'dawn-horizon')">新建一窗晨昏（时间和天气）</button>
            <button class="btn sm" style="margin-top:8px" @click="copySdkDoc">复制完整协议给 AI</button>
          </div>
          <div v-if="codeError" class="cs-code-err">
            <span>JS 运行异常：{{ codeError }}</span>
            <button class="btn sm ghost" @click="codeError = ''">关闭</button>
          </div>
          <div v-if="draftWarning" class="cs-draft-banner">草稿空间不足，请在切换作品或退出前手动保存。</div>
          <div class="cs-wb-foot cs-code-foot">
            <button class="btn sm" @click="reloadCodePreview"><RefreshOutline class="ico" />热重载</button>
            <button class="btn sm" @click="saveCodeScene(false)"><SaveOutline class="ico" />保存</button>
            <button class="btn sm primary" @click="saveCodeScene(true)"><CheckmarkOutline class="ico" />保存并应用</button>
          </div>
        </aside>
      </div>
    </div>
  </div>
</template>

<style scoped>
.workshop-files{display:flex;align-items:center;gap:7px;margin-bottom:10px;flex-wrap:wrap}
.workshop-files select{flex:1;min-width:95px;width:0;color:var(--text);background:var(--panel)}
.workshop-files option{background:var(--bg);color:var(--text)}
</style>
