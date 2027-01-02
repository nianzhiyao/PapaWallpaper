<script setup>
import AboutPanel from './AboutPanel.vue'
import StoragePrompt from './components/StoragePrompt.vue'
import FirstRun from './components/FirstRun.vue'
import FirstUsage from './FirstUsage.vue'
import { ref, reactive, computed, defineAsyncComponent, onMounted, onBeforeUnmount, onErrorCaptured, nextTick, watch } from 'vue'
import {
  PeopleOutline, CompassOutline, HeartOutline, Heart, FolderOpenOutline, AlbumsOutline, CloudDownloadOutline,
  SettingsOutline, SearchOutline, MoonOutline, SunnyOutline, DesktopOutline, PulseOutline,
  PlayOutline, PauseOutline, VolumeHighOutline, VolumeMuteOutline, ChevronBackOutline,
  ChevronForwardOutline, CloseOutline, RemoveOutline, SquareOutline, ScanOutline, DownloadOutline,
  Paw, CheckmarkOutline, SparklesOutline, ImageOutline, GridOutline,
  ColorPaletteOutline, RefreshOutline, FolderOutline, TrashOutline, AddOutline,
  LayersOutline, OptionsOutline, InformationCircleOutline,
  OpenOutline, SaveOutline, SpeedometerOutline,
  ExpandOutline, ArrowUpOutline, ArrowDownOutline, ChevronDownOutline, LinkOutline,
  PhonePortraitOutline, MenuOutline, CodeSlashOutline, CreateOutline, GlobeOutline
} from '@vicons/ionicons5'
import CustomSelect from './components/CustomSelect.vue'
import SourcePillPicker from './components/SourcePillPicker.vue'
import { loginHint, manualAuth } from './sourceAccess.js'
import SourceAccount from './components/SourceAccount.vue'
import WallpaperCard from './components/WallpaperCard.vue'
import LayoutWorkshop from './components/LayoutWorkshop.vue'
import GallerySearch from './components/GallerySearch.vue'
import { useGalleryLayout, layoutCardMetrics, layoutStyle, tokenStyle, displayTokens, dialogBindings } from './gallery-layout/index.js'
import ContextMenu from './components/ContextMenu.vue'
import FloatingCapsule from './components/FloatingCapsule.vue'
import SkinDecor from './components/SkinDecor.vue'
import SkinMascot from './components/SkinMascot.vue'
import { SKINS, customLabel, petForTheme } from './themePets.js'
import ShafaStory from './components/ShafaStory.vue'
import './shafa.css'
const DevicePreviewStage = defineAsyncComponent(() => import('./components/DevicePreviewStage.vue'))
const ThemeBuilderModal = defineAsyncComponent(() => import('./components/ThemeBuilderModal.vue'))
const SourcesModal = defineAsyncComponent(() => import('./components/SourcesModal.vue'))
const CreatorStudio = defineAsyncComponent(() => import('./components/CreatorStudio.vue'))
import { fileSizeMb, fitLabel, friendlyMediaTitle, isUnsupportedBrowserVideo, normalize, resLabel, sizeLabel, thumbSrc, previewSrc, videoSrc } from './media.js'
import officialIcon from './assets/app_icon.png'
import communityIcon from './assets/community.png'

const ACCENTS = [
  { name: '石墨', value: '#8f96a3', second: '#c3c9d2' },
  { name: '银灰', value: '#a7adb8', second: '#d7dbe2' },
  { name: '暖砂', value: '#b3a28b', second: '#d8cbb8' },
  { name: '苔绿', value: '#8d9c8a', second: '#b7c4b4' },
  { name: '雾蓝', value: '#8794a6', second: '#b4bfd0' },
  { name: '墨黑', value: '#5d6470', second: '#9aa2ae' }
]

const state = reactive({
  booted: false,
  edition: 'public',
  appName: '云窗桌面', officialBuild: false,
  view: 'discover',
  kind: 'home',
  filter: 'all',
  page: 1,
  pages: 2000,
  total: 24000,
  hasMore: true,
  loadingMore: false,
  loadMoreError: '',
  pageError: '',
  scanLimited: false,
  scannedPages: 0,
  appendMode: false,
  items: [],
  loading: true,
  reqId: 0,
  q: '',
  settings: {
    theme: 'dark', accent: '#8f96a3', accentAuto: false, skin: 'obsidian', staticBackground: false, activeSource: 'wallhaven', disabledSources: [], themeOverrides: {}, fx: 'full', fxIntensity: 70, volume: 0, muted: true, energySave: true,
    maximizedPause: false, smartCover: true, batteryPause: true, autoMuteOther: true, fit: 'cover', speed: 1, brightness: 0, contrast: 0,
    saturation: 0, hue: 0, autostart: false, autostartDelay: false, webviewSleep: true, webviewSleepDelay: 10, sceneDeepSleep: true, sceneDeepSleepDelay: 30, sceneInteractive: true, sceneFps: 30,
    autoCheckUpdate: true, skippedVersion: '', lastSeenVersion: '',
    priority: 'normal', closeToTray: true, downloadDir: '',
    previewAuto: 'hover', columns: 4, interval: 30, playlistId: '', rules: [], playlists: [],
    favorites: [], current: {}, userPaused: false
  },
  library: [],
  favorites: [],
  monitors: [],
  engine: { paused: false, userPaused: false, energyPaused: false, autoMuted: false, ready: false, slots: [], volume: 0, muted: true },
  version: '0.1.2',
  buildInfo: { commit: '', buildTime: '', title: '', summary: '', notes: [] },
  appDir: '',
  windowMaximized: false,
  downloadDir: ''
})

// Optional, independently persisted declarative gallery layout. Classic is untouched.
const galleryLayout = useGalleryLayout(() => state.view, () => creatorSubView.value)
const layoutSelected = galleryLayout.selected
const layoutActive = galleryLayout.active
const layoutProfile = galleryLayout.profile
const layoutV2=galleryLayout.v2
const layoutViewDoc=galleryLayout.viewDoc
const layoutCreatorConfig=computed(()=>layoutV2.value?layoutSelected.value.layout.creator:null)
const palette=computed(()=>layoutV2.value?displayTokens(layoutSelected.value,resolvedTheme.value):layoutSelected.value?.tokens)
const layoutTokens=computed(()=>layoutV2.value?tokenStyle(palette.value):null)
const toolsOpen=ref(false)
const toolsMenu=computed(()=>layoutV2.value&&layoutActive.value&&layoutProfile.value?.sidebar==='none')
const toolButton=ref(null)
function closeTools(e){
  if(!toolsOpen.value)return
  if(e.type==='keydown'){
    if(e.key!=='Escape')return
    toolButton.value?.focus()
  }else if(e.target?.closest?.('.gl-tools,.gl-more'))return
  toolsOpen.value=false
}
watch([layoutSelected,layoutActive,toolsMenu,()=>state.view],()=>{toolsOpen.value=false})
onMounted(()=>{
  document.addEventListener('pointerdown',closeTools,true)
  document.addEventListener('keydown',closeTools)
})
onBeforeUnmount(()=>{
  document.removeEventListener('pointerdown',closeTools,true)
  document.removeEventListener('keydown',closeTools)
})
function layoutDialog(key){return layoutV2.value?layoutSelected.value.layout.dialogs[key]:null}
function layoutDialogBindings(key){
  const config=layoutDialog(key)
  if(!config)return {}
  const bindings=dialogBindings(config,key)
  return {...bindings,style:{...layoutTokens.value,...bindings.style}}
}
const layoutSwitching=ref(false)
let layoutSwitchRaf=0
watch(layoutActive,() => {
  layoutSwitching.value=true
  if(layoutSwitchRaf)cancelAnimationFrame(layoutSwitchRaf)
  layoutSwitchRaf=requestAnimationFrame(()=>{layoutSwitchRaf=requestAnimationFrame(()=>{layoutSwitchRaf=0;layoutSwitching.value=false})})
})
onBeforeUnmount(()=>{if(layoutSwitchRaf)cancelAnimationFrame(layoutSwitchRaf)})

const gallerySearchProps = computed(() => ({
  modelValue:state.q, placeholder:layoutActive.value ? layoutViewDoc.value.layout.search.placeholder : topSearchPlaceholder.value,
  focused:searchFocused.value, history:searchHistory.value, tags:hotTags.value
}))
function focusGallerySearch(){(document.querySelector('[data-gallery-search] input')||document.querySelector('input[data-gl-creator-search]'))?.focus()}
watch(() => [layoutActive.value,layoutProfile.value?.search,state.view],() => {searchFocused.value=false})
function chooseGalleryLayout(doc) {
  try {
    galleryLayout.choose(doc)
    toast(doc ? '已切换'+(doc.version===2?'全界面':'探索')+'布局：'+doc.name : '已恢复经典布局')
    nextTick(() => { measureVirtualGrid(); setupAutoplay(); setupSentinel() })
  } catch (err) { toast('布局未改动：'+String(err.message||err).slice(0,120),'error') }
}
const currentItem = ref(null)
const previousItem = ref(null)
const customMascots = ref({})
// The native boot message may be followed by a separate, delayed theme/mascot manifest.
const mascotReady = ref(false)
const pendingMascotImports = new Map()
const customThemes = ref([])
const customSources = ref([])
const scenesList = ref([])
const hardwareAccessState = ref({ preview: null, desktop: [], samplerActive: false })
const hardwareHostVisible = ref(true)
let lastHardwareSequence = -1
const audioAccessState = ref({ preview: null, desktop: [], samplerActive: false })
let lastAudioSequence = -1
const importedForEdit = ref(null)
const creatorRef = ref(null)
const creatorFocusSceneId = ref('')
const creatorSubView = ref('library')
const catScrollEl = ref(null)
const catPopoverOpen = ref(false)
const themeUrlModalOpen = ref(false)
const themeUrlModalInput = ref('')
const sceneWeather = ref({ offline: true, kind: 'clear' })
const perf = reactive({ workingSetMb: 0, privateMb: 0, mode: 'idle', paused: false, sceneFps: 30 })
const sourceSavedSeq = ref(0)
const sourceTestResultsById = reactive({})
const sourceTestingIds = reactive({})
const confirmDelThemeId = ref('')
let confirmDelThemeTimer = 0
const appIcon = computed(() => state.officialBuild ? officialIcon : communityIcon)
const portal = reactive({data: null, syncing: false, error: '', syncedAt: ''})
function clearPortal(message = '') {
  Object.assign(portal, {data: null, syncing: false, error: message, syncedAt: ''})
}
function syncPortal(manual = false) {
  if (!releaseChannel.value || updateState.checking || updateState.downloading || modal.update || portal.syncing) return
  if (!manual && state.settings.autoCheckUpdate === false) return
  portal.syncing = true
  portal.error = ''
  send({cmd:'sync_portal', manual})
}
const releaseChannel = ref('')
const officialOrigin = ref('')
const updateState = reactive({
  checking: false,
  statusText: '尚未检查', syncedAt: '', checkFailed: false,
  latestVersion: '',
  releaseDate: '',
  title: '',
  notes: [],
  downloadUrl: '',
  bytesPerSecond: 0, received: 0, lanes: 0,
  verified: false, installing: false, cancelled: false, verifying: false,
  fileSize: '',
  sha256: '',
  downloading: false,
  percent: 0,
  error: ''
})
const pickedSceneMedia = ref(null)
const sceneCodeData = ref(null)
const pendingSceneSaves = new Map()
const importQueue = ref([])
const sceneImportConflict = computed(() => importQueue.value[0] || null)
let sceneSaveSeq = 0
let pendingDetailSync = null
const sourceTestResult = ref(null)
const pickedSourceFolder = ref('')
const pickedThemeMascot = ref('')
const authPromptSource = ref(null)
const authPromptReason = ref('')
const activeCustomCatId = ref('')
const activeCustomFilters = reactive({})
const searchFocused = ref(false)
const BASE_HOT_TAGS = ['4K', '动态', '二次元', '风景', '可爱', '极简', '赛博', '星空']
const hotTags = computed(() => {
  const cs = activeCustomSourceObj.value
  if (cs && Array.isArray(cs.hotTags) && cs.hotTags.length) return cs.hotTags.slice(0, 10)
  if (!showBuiltinMediaFilter.value) return BASE_HOT_TAGS.filter((t) => t !== '动态')
  return BASE_HOT_TAGS
})
const hasFilterBar = computed(() => {
  if (state.view !== 'discover') return showBuiltinMediaFilter.value
  return activeCustomCategories.value.length > 0 ||
    activeCustomFiltersSchema.value.length > 0 ||
    showBuiltinMediaFilter.value
})
function onCatWheel(e) {
  const el = catScrollEl.value
  if (!el || !e) return
  if (Math.abs(e.deltaY) > Math.abs(e.deltaX)) {
    el.scrollLeft += e.deltaY
  }
}
function releaseAllDomVideos() {
  try {
    document.querySelectorAll('video').forEach((v) => {
      try { v.pause() } catch (e) {}
    })
  } catch (e) {}
}
const workshopTab = ref('builtin')
const themeBuilder = reactive({ open: false, tab: 'create', editing: null })
const detailColors = ref([])
const activeEyePreset = ref('orig')
const detailSyncDesktop = ref(false)
const detailDraft = reactive({ fit: 'cover', speed: 1, brightness: 0, contrast: 0, saturation: 0, hue: 0, eyePreset: 'orig' })
const EYE_PRESETS = [
  { key: 'orig', label: '原图高清', brightness: 0, contrast: 0, saturation: 0, hue: 0 },
  { key: 'soft', label: '护眼柔和', brightness: -14, contrast: -12, saturation: -10, hue: 0 },
  { key: 'night', label: '暗夜深邃', brightness: -28, contrast: 8, saturation: -6, hue: 0 }
]
const toasts = ref([])
const hoverId = ref('')
const detailVideo = ref(null)
const modal = reactive({ detail: false, topo: false, playlist: false, rules: false, sources: false, appearance: false, spotlight: false, diagnostics: false, update: false, whatsNew: false, settings: false })
const welcomeOpen = ref(false)
const desktopIcons = ref(null)
const needsUsageChoice = ref(false)
const updateVisible = computed(() => modal.update && !welcomeOpen.value && !needsUsageChoice.value)
function readIcons() { send({ cmd: 'desktop_icons' }) }
watch(() => welcomeOpen.value || (modal.settings && settingsTab.value === 'system'), visible => {
  if (visible) readIcons()
})
function finishWelcome(values) {
  if (saveTimer) saveNow()
  if (typeof values.autostart === 'boolean') state.settings.autostart = values.autostart
  if (typeof values.staticBackground === 'boolean') state.settings.staticBackground = values.staticBackground
  send({ cmd: 'finish_welcome', ...values })
  guideStep.value = null
  welcomeOpen.value = false
}
let usagePromptHandled = false
const settingsTab = ref('appearance') // appearance | playback | interactive | system | about
// The tour borrows the real controls without opening tools, changing the saved layout
// or leaving a creator draft. Replay returns to the original settings tab.
const guideStep = ref(null)
const guidePanel = computed(() => guideStep.value?.panel)
const shownWorkshop = computed(() => guidePanel.value === 'theme' ? 'builtin' : workshopTab.value)
const shownTab = computed(() => guideStep.value?.tab || settingsTab.value)
const compactSidebar = computed(() => !welcomeOpen.value && sidebarCollapsed.value)
// 本版日志只在关于页主动查看。新版本提醒与后台服务公告各有独立入口。
const sidebarBeforeCreator = ref(false)
const sunTick = ref(Date.now())
let sunTimer = 0
const CLICK_FX_STYLES = [
  { key: 'ripple', label: '水波涟漪' },
  { key: 'spark', label: '星芒绽放' },
  { key: 'ring', label: '光环扩散' },
  { key: 'none', label: '关闭' }
]
const detailItem = ref(null)
const detailTab = ref('adjust')
const detailMonitor = ref(-1)
const videoState = reactive({ playing: true, muted: true, time: 0, duration: 0 })
const applyState = reactive({ active: false, id: '', title: '', percent: 0, stage: '', error: '' })
const topoSelected = ref(0)
const topoPick = ref(null)
const diag = ref(null)
const spotQ = ref('')
const spotIndex = ref(0)
const spotInput = ref(null)
const pl = reactive({ list: [], cur: 0 })
const rulesDraft = ref([])
const rulesProcesses = ref([])
const rulesNewExe = ref('')
const rulesNewAction = ref('pause')
// Search input is mounted in exactly one trusted region.
const isMock = ref(false)
const gridEl = ref(null)
const innerScroll = ref(null), outerScroll = ref(null)
const flowGallery=computed(()=>layoutV2.value&&layoutActive.value&&state.view!=='creator')
const scrollEl = computed(()=>flowGallery.value?outerScroll.value:innerScroll.value)
const sentinelEl = ref(null)
const sidebarCollapsed = ref(false)
const detailZen = ref(false)
const detailList = ref([])
const detailMediaEl = ref(null)
const autoPlayIds = ref([])
const heroIndex = ref(0)
const heroCollapsed = ref(false)
const heroScroll = ref(0)
const backTopShown = ref(false)
const isInfinite = computed(() => state.view === 'discover' && heroCollapsed.value)
const showPagerRail = computed(() => state.view === 'discover' && !heroCollapsed.value)
const backTopVisible = computed(() => isInfinite.value && backTopShown.value)
const gridKey = computed(() => `${state.view}-${state.kind}-${state.filter}-${isInfinite.value ? 1 : state.page}`)
const brokenHeroIds = reactive({})
// A single local cover introduces the studio. Keep the selection stable as
// thumbnails, settings, playback and search results arrive.
const studioCovers = {
  'koi-pond': ['轻点水面投喂锦鲤，看看池塘的四季变化。', '50% 50%'],
  'attic-white-cat': ['陪雪团玩毛线球，听窗外的雨声。', '50% 76%'],
  'zen-pavilion': ['在湖心听雨、读诗，留一段专注时光。', '50% 51%'],
  'bakery-orange-cat': ['摸摸小橘的头，陪它到窗边晒太阳。', '50% 74%']
}
const studioPick = ref(Math.floor(Math.random() * Object.keys(studioCovers).length))
const studioFeature = computed(() => {
  const candidates = scenesList.value.filter(sc => sc.builtin && sc.thumbUrl &&
    Object.hasOwn(studioCovers,sc.id) && !brokenHeroIds['scene:' + sc.id])
  const sc = candidates[studioPick.value % candidates.length]
  if (!sc) return null
  const [intro,position] = studioCovers[sc.id]
  return { id:'scene:' + sc.id, sceneId:sc.id, kind:'scene', provider:'scene',
    title:sc.name, intro, position, thumb:sc.thumbUrl, preview:sc.thumbUrl,
    sceneProps:sc.savedProps || {}, isVideo:false }
})
const heroPool = computed(() => {
  const pool = studioFeature.value ? [studioFeature.value] : []
  const curSrc = activeSourceId.value
  const add = it => {
    if (!it || it.kind==='scene' || it.provider!==curSrc || brokenHeroIds[it.id] ||
        pool.some(v=>v.id===it.id) || !(thumbSrc(it) || previewSrc(it) || videoSrc(it))) return
    pool.push(it)
  }
  add(nowPlaying.value)
  for (const videosOnly of [true,false]) {
    for (const it of listItems.value) {
      if (pool.length >= 5) break
      if (!videosOnly || it.isVideo) add(it)
    }
  }
  return pool
})
function onHeroImageError(it, ev) {
  if (!it || !it.id) return
  const small = thumbSrc(it)
  if (small && ev.target.getAttribute('src') !== small) {
    ev.target.src = small
    return
  }
  brokenHeroIds[it.id] = true
}
const heroItem = computed(() => {
  const pool = heroPool.value
  return pool.length ? pool[heroIndex.value % pool.length] : null
})
const heroParallax = computed(() => {
  if (heroCollapsed.value) return {}
  const y = Math.max(0, Math.min(heroScroll.value, 600))
  return {
    '--hero-y': `${(y * 0.12).toFixed(1)}px`,
    '--hero-scale': (1 + Math.min(y / 6000, 0.03)).toFixed(3),
    '--hero-opacity': Math.max(0.45, 1 - y / 1100).toFixed(2)
  }
})
const detailOrigin = ref(null)
const hoverItem = ref(null)
const ctx = reactive({ open: false, x: 0, y: 0, item: null })
const dragActive = ref(false)
let dragCounter = 0

let searchTimer = null
let saveTimer = null
let toastSeq = 0
let io = null
let sentinelIo = null
let autoRaf = 0
let autoFillAllowed = true
let lastAutoLoadAt = 0
let pendingUserScroll = false
let autoRetryTimer = 0
let pendingPage = 1
let scrollRaf = 0
let pendingRestoreScroll = 0

const mainNav = [
  { key: 'discover', label: '探索画廊', icon: CompassOutline },
  { key: 'creator', label: '创造模式', icon: SparklesOutline },
  { key: 'favorites', label: '我的收藏', icon: HeartOutline },
  { key: 'library', label: '本地壁纸库', icon: FolderOpenOutline },
]
const layoutNavItems = computed(() => layoutActive.value
  ? layoutViewDoc.value.layout.navigation.items.map(key => mainNav.find(n => n.key===key)).filter(Boolean)
  : mainNav)
const toolNav = [
  { key: 'playlist', label: '播放列表', icon: AlbumsOutline, modal: true },
  { key: 'sources', label: '壁纸源', icon: CloudDownloadOutline, modal: true },
  { key: 'rules', label: '应用规则', icon: OptionsOutline, modal: true },
  { key: 'appearance', label: '外观', icon: ColorPaletteOutline, modal: true },
  { key: 'diagnostics', label: '引擎诊断', icon: PulseOutline, modal: true }
]

const filters = [
  { key: 'all', label: '全部' },
  { key: 'video', label: '视频' },
  { key: 'image', label: '静态' }
]

function viewBase() {
  if (state.view === 'favorites') return state.favorites
  if (state.view === 'library') return state.library
  return state.items
}

const listItems = computed(() => {
  let arr = [...viewBase()]
  if (state.filter === 'video') arr = arr.filter((it) => it.isVideo)
  else if (state.filter === 'image') arr = arr.filter((it) => !it.isVideo)
  const q = normalize(state.q).trim()
  if (q && state.view !== 'discover') {
    arr = arr.filter((it) => [it.title, it.typeName, it.rw + '×' + it.rh, ...(it.labels || []), it.localPath]
      .some((v) => normalize(v).includes(q)))
  }
  return arr
})

const storagePrompt = ref(null)
const selectingLibrary = ref(false)
const selectedKeys = ref(new Set())
let selectionAnchor = ''
const libraryKey = (row) => JSON.stringify([row.id || '', row.localPath || ''])
const selectableRows = computed(() => state.view === 'library' ? listItems.value.filter(row => !row.builtinWallpaper) : [])
const selectedRows = computed(() => selectableRows.value.filter(row => selectedKeys.value.has(libraryKey(row))))
const selectedAll = computed(() => selectableRows.value.length > 0 && selectedRows.value.length === selectableRows.value.length)
const defaultCacheDir = computed(() => (state.appDir || '') + '\\wallpapers')
const cacheDir = computed(() => state.settings.wallpaperCacheDir || defaultCacheDir.value)
function resetSelection(exit = true) {
  selectedKeys.value = new Set()
  selectionAnchor = ''
  if (exit) selectingLibrary.value = false
}
watch(() => state.view, () => { resetSelection(); ctx.open = false })
watch(() => [state.filter, state.q], () => { if (selectingLibrary.value) resetSelection(false) })
watch(() => state.library, () => {
  if (!selectingLibrary.value) return
  selectedKeys.value = new Set(selectedRows.value.map(libraryKey))
  if (!selectableRows.value.length) resetSelection()
})
function selectAllLibrary() {
  selectingLibrary.value = true
  selectionAnchor = ''
  selectedKeys.value = new Set(selectableRows.value.map(libraryKey))
}
function toggleSelected(it, e = {}) {
  if (!it || it.builtinWallpaper) return
  selectingLibrary.value = true
  const key = libraryKey(it)
  const keys = selectedKeys.value
  const rows = selectableRows.value
  const first = e.shiftKey && selectionAnchor ? rows.findIndex(row => libraryKey(row) === selectionAnchor) : -1
  const last = rows.findIndex(row => libraryKey(row) === key)
  if (last < 0) return
  if (first >= 0) {
    for (let i = Math.min(first, last); i <= Math.max(first, last); ++i) keys.add(libraryKey(rows[i]))
  } else {
    if (keys.has(key)) keys.delete(key)
    else keys.add(key)
    selectionAnchor = key
  }
}
function openLibraryCard(it, e) {
  if (state.view === 'library' && (selectingLibrary.value || e?.ctrlKey || e?.shiftKey || e?.metaKey)) {
    if (e?.detail !== 2) toggleSelected(it, e)
    return
  }
  openDetail(it, e)
}
function askRemove(rows, trash = false) {
  if (!rows.length || storagePrompt.value) return
  storagePrompt.value = {
    type: 'library_remove', trash, title: displayTitle(rows[0]),
    active: rows.some(row => row.localPath && activeKeySet.value.has(row.localPath)),
    items: rows.map(row => ({ id: row.id || '', path: row.localPath || '' }))
  }
}
function confirmStorage({ scope, trash }) {
  const r = storagePrompt.value
  if (!r) return
  storagePrompt.value = null
  if (r.type === 'cache_preview') {
    send({ cmd: 'clear_cache', scope, token: r.token })
  } else if (r.type === 'library_remove') {
    if (trash && r.active) { cancelPendingApplies(); applyState.active = false }
    send({ cmd: 'library_remove', items: r.items, moveToTrash: !!trash, stopActive: !!trash && r.active })
    resetSelection()
  }
}

const headTitle = computed(() => {
  if (state.view === 'favorites') return '我的收藏'
  if (state.view === 'library') return '本地壁纸库'
  if (state.view === 'settings') return '设置'
  return '探索画廊'
})
const headSub = computed(() => {
  if (state.view === 'favorites') return `${listItems.value.length} 张收藏壁纸 · 双击即可设为桌面`
  if (state.view === 'library') {
    const miss = missingLibraryCount.value
    return `${listItems.value.length} 张本地壁纸${miss ? ` · ${miss} 条路径失效` : ' · 支持拖入文件或文件夹导入'}`
  }
  if (state.view === 'settings') return '所有设置实时生效，并与系统托盘保持同步'
  if (state.scanLimited) return `已扫描前 ${state.scannedPages} 页 · 已命中 ${listItems.value.length} 张`
  if (normalize(state.q).trim()) return `搜索 · 第 ${state.page} 页`
  if (state.filter === 'video') return `视频 · 第 ${state.page} 页`
  if (state.filter === 'image') return `静态 · 第 ${state.page} 页`
  if (countIsPageOnly.value) return '第 ' + state.page + ' 页 · 本页 ' + state.total + ' 张'
  const count = Number(state.total || 0).toLocaleString('en-US')
  return `${count} 张 · 第 ${state.page} / ${Math.max(1, state.pages)} 页`
})
// Session-only catalogs are deliberately separate from customSources and settings.
const temporaryCatalog = ref(null)
const enabledSourceOptions = computed(() => {
  const disabled = Array.isArray(state.settings.disabledSources) ? state.settings.disabledSources : []
  const opts = []
  if (!disabled.includes('builtin:original')) opts.push({ label:'爬爬壁纸 · 原创', value:'builtin:original', hint:'内置 · 离线可用' })
  if (!disabled.includes('wallhaven')) opts.push({ label: 'Wallhaven 4K', value: 'wallhaven' })
  for (const s of customSources.value) {
    if (s && s.id && s.enabled !== false) opts.push({ label: s.name || s.id, value: s.id,
      hint: loginHint(s) })
  }
  if (!opts.length) opts.push({label:'爬爬壁纸 · 原创',value:'builtin:original'})
  if (temporaryCatalog.value) opts.push({ value: temporaryCatalog.value.id, label: temporaryCatalog.value.name, hint: '临时浏览' })
  return opts
})
const activeSourceId = computed(() => {
  if (temporaryCatalog.value) return temporaryCatalog.value.id
  const def = 'builtin:original'
  const cur = state.settings.activeSource || def
  if (enabledSourceOptions.value.some((o) => o.value === cur)) return cur
  return enabledSourceOptions.value[0]?.value || def
})
const activeCustomSourceObj = computed(() => {
  if (temporaryCatalog.value) return temporaryCatalog.value
  const id = activeSourceId.value
  return customSources.value.find((s) => s && s.id === id) || null
})

const sourcePanel = ref(null)
const sourceAccess = ref({})
const blockedByLogin = computed(() => {
  const s = activeCustomSourceObj.value
  return !!(s?.account?.device && s.account.loginRequired && (!s.hasAuthSaved || sourceAccess.value.expired))
})
let deferredGallery = null, quotaTimer, quotaReq = '', statusReq = '', statusTimeout
let lastGalleryQuery, pagePending = false, quotaDeferred = false, lastSync = 0
const separateStatus = computed(() => !!activeCustomSourceObj.value?.account?.statusUrl)
function clearSourceAccess() {
  clearTimeout(quotaTimer)
  clearTimeout(statusTimeout)
  sourceAccess.value = {}
  quotaReq = statusReq = ''
  lastGalleryQuery = null
  pagePending = quotaDeferred = false
  lastSync = 0
}
watch(activeSourceId, clearSourceAccess, { flush:'sync' })
function refreshQuota(id = activeSourceId.value, delay = 300) {
  const cfg = activeCustomSourceObj.value?.account
  if (id !== activeSourceId.value || !cfg || (!cfg.memberPath && !cfg.remainingPath) || blockedByLogin.value || sourceAccess.value.expired) return
  clearTimeout(quotaTimer)
  quotaTimer = setTimeout(() => {
    if (id !== activeSourceId.value || blockedByLogin.value || sourceAccess.value.expired) return
    if (state.view !== 'discover' || document.hidden) { quotaDeferred = true; return }
    quotaDeferred = false
    if (separateStatus.value) {
      statusReq = crypto.randomUUID()
      clearTimeout(statusTimeout)
      statusTimeout = setTimeout(() => {
        statusReq = ''
        sourceAccess.value = { failed:true }
      }, 30000)
      send({ cmd:'source_status', id, reqId:statusReq })
      return
    }
    // Replay the current query only when idle. Never reset the page or lose a filter.
    if (pagePending) { quotaDeferred = true; return }
    if (!lastGalleryQuery || lastGalleryQuery.provider !== id) return
    quotaReq = String(++state.reqId)
    send({ ...lastGalleryQuery, reqId:quotaReq })
  }, delay)
}
function resumeQuota() {
  if (document.hidden || state.view !== 'discover' || statusReq || quotaReq) return
  if (quotaDeferred || (lastSync && Date.now() - lastSync >= 60000)) refreshQuota()
}
watch(() => state.view, view => {
  if (view === 'discover') resumeQuota()
})
function expireStatus() {
  clearTimeout(statusTimeout)
  statusReq = ''
  sourceAccess.value = { expired:true }
  if (blockedByLogin.value) { state.items = []; state.hasMore = false; state.total = 0 }
}
function manualLogin(src) {
  authPromptReason.value = ''
  authPromptSource.value = src
}
const activeCustomCategories = computed(() => {
  const s = activeCustomSourceObj.value
  return (s && Array.isArray(s.categories) && s.categories.length) ? s.categories : []
})
const activeCustomFiltersSchema = computed(() => {
  const s = activeCustomSourceObj.value
  return (s && Array.isArray(s.filters) && s.filters.length) ? s.filters : []
})
const isWallpaperManifest = computed(() => {
  const src = activeCustomSourceObj.value
  return src?.type === 'json_feed' && src.listPath === 'wallpapers' && src.pagination?.mode === 'local'
})
const showTopSearch = computed(() => {
  if (layoutV2.value && state.view==='creator') return false
  if (state.view !== 'discover') return true
  const id = activeSourceId.value
  const cs = activeCustomSourceObj.value
  if (cs) {
    if (cs.type === 'local_folder' || isWallpaperManifest.value) return true
    return !!(cs.search && typeof cs.search === 'object')
  }
  return true
})
const topSearchPlaceholder = computed(() => {
  if (state.view === 'discover' && activeCustomSourceObj.value?.search?.placeholder) {
    return activeCustomSourceObj.value.search.placeholder
  }
  return '搜索标签、分辨率、壁纸编号…'
})
const showBuiltinMediaFilter = computed(() => {
  if (state.view !== 'discover') return true
  if (activeCustomSourceObj.value?.type === 'local_folder' || isWallpaperManifest.value) return true
  return false
})
const activeSourceLabel = computed(() => {
  const hit = enabledSourceOptions.value.find((o) => o.value === activeSourceId.value)
  return hit ? hit.label : 'Wallhaven 4K'
})
const viewEyebrow = computed(() => state.view === 'discover' ? `${activeSourceLabel.value} · 今日精选` : '本地壁纸')
const missingLibraryCount = computed(() => state.library.filter((x) => x && x.missing).length)
const navCount = (key) => key === 'favorites' ? state.favorites.length : key === 'library' ? state.library.length : 0
const gridCols = computed(() => {
  if (gridLayoutMetrics.value) return gridLayoutMetrics.value.count
  let cols = Math.min(6, Math.max(2, Number(state.settings.columns) || 4))
  return cols
})
const gridStyle = computed(() => ({
  gridTemplateColumns: `repeat(${gridCols.value}, minmax(0, 1fr))`,
  ...(gridLayoutMetrics.value ? { gap: gridLayoutMetrics.value.gap+'px' } : {})
}))
const cardKindKey = computed(() => 'home')

// Row-virtualized gallery window: mounts only visible rows + overscan (~28-44 cards)
// so loading 500-2000+ wallpapers stays 60fps with minimal DOM & GPU texture memory.
const GRID_GAP = 18
const vGridWidth = ref(1080)
const gridLayoutMetrics = computed(() => layoutActive.value && state.view!=='creator'
  ? layoutCardMetrics(layoutViewDoc.value,layoutProfile.value,cardKindKey.value,vGridWidth.value)
  : null)
const layoutRootStyle = computed(() => {
  if(!layoutActive.value)return layoutV2.value?layoutTokens.value:undefined
  const p=layoutProfile.value,d=layoutViewDoc.value
  const regions=[],cols=[]
  if(p.nav==='left'||p.nav==='rail'){regions.push('nav');cols.push(p.left+'px')}
  if(p.sidebar==='left'){regions.push('tools');cols.push(p.right+'px')}
  regions.push('main');cols.push('minmax(0,1fr)')
  if(p.sidebar==='right'){regions.push('tools');cols.push(p.right+'px')}
  const rows=[regions.map(()=> 'title').join(' ')],sizes=['auto']
  if(p.nav==='top'){rows.push(regions.map(()=> 'nav').join(' '));sizes.push('auto')}
  if(p.sidebar==='none'&&!toolsMenu.value){rows.push(regions.map(()=> 'tools').join(' '));sizes.push('auto')}
  rows.push(regions.join(' '));sizes.push('minmax(0,1fr)')
  if(p.nav==='bottom'){rows.push(regions.map(()=> 'nav').join(' '));sizes.push('auto')}
  return {...layoutStyle({...d,tokens:palette.value},p,gridLayoutMetrics.value),
    '--gl-columns':cols.join(' '),'--gl-rows':sizes.join(' '),'--gl-areas':rows.map(r=>'"'+r+'"').join(' ')}
})
const vViewportH = ref(800)
const vGridTop = ref(0)
const vStartRow = ref(0)
const vEndRow = ref(12)
let vResizeObs = null
let vLastScrollTop = 0

const vRowStride = computed(() => {
  const cols = gridCols.value
  const layout = gridLayoutMetrics.value
  const gap = layout?.gap ?? GRID_GAP
  const w = Math.max(layout ? 120 : 320, vGridWidth.value)
  const cardW = Math.max(80, (w - gap * (cols - 1)) / cols)
  const k = cardKindKey.value
  const ratio = layout?.ratio ?? (k === 'mobile' ? (16 / 9) : (k === 'head' ? 1 : (9 / 16)))
  return layout ? (Math.max(0,cardW-2)*ratio+2+layout.caption+gap) : Math.round(cardW * ratio) + 2 + gap
})
const vTotalRows = computed(() => Math.ceil(listItems.value.length / gridCols.value))
const isVirtualized = computed(() => listItems.value.length > 48)
const visibleListItems = computed(() => {
  const arr = listItems.value
  if (!isVirtualized.value) return arr
  const cols = gridCols.value
  const s = Math.max(0, Math.min(vTotalRows.value, vStartRow.value))
  const e = Math.max(s, Math.min(vTotalRows.value, vEndRow.value))
  return arr.slice(s * cols, e * cols)
})
const vTopPad = computed(() => {
  if (!isVirtualized.value || vStartRow.value <= 0) return 0
  return Math.max(0, vStartRow.value * vRowStride.value - (gridLayoutMetrics.value?.gap ?? GRID_GAP))
})
const vBottomPad = computed(() => {
  if (!isVirtualized.value) return 0
  const rem = Math.max(0, vTotalRows.value - vEndRow.value)
  return rem > 0 ? Math.max(0, rem * vRowStride.value - (gridLayoutMetrics.value?.gap ?? GRID_GAP)) : 0
})

function updateVirtualWindow(scrollTopVal) {
  const total = vTotalRows.value
  if (listItems.value.length <= 48) {
    if (vStartRow.value !== 0) vStartRow.value = 0
    if (vEndRow.value !== total) vEndRow.value = total
    return
  }
  const stride = Math.max(60, vRowStride.value)
  const relY = Math.max(0, scrollTopVal - vGridTop.value)
  const s = Math.max(0, Math.floor(relY / stride) - 3)
  const e = Math.min(total, Math.ceil((relY + Math.max(400, vViewportH.value)) / stride) + 4)
  if (s !== vStartRow.value) vStartRow.value = s
  if (e !== vEndRow.value) vEndRow.value = e
}

// The first visible wallpaper, not the old pixel distance, survives a change
// in grid density. Keep the same item through intermediate resize notifications.
let measuredGrid=null, scrollAnchor=null, restoredTop=-1, anchorUpdate=0
function rememberRow(top) {
  const g=measuredGrid
  if(!g||top<=g.start||g.key!==gridKey.value){scrollAnchor=null;return}
  const row=(top-g.start)/g.stride
  const index=Math.floor(row)*g.cols
  scrollAnchor={index,fraction:row%1,id:listItems.value[index]?.id}
}
function measureVirtualGrid() {
  const sc = scrollEl.value
  const gr = gridEl.value
  if (sc) vViewportH.value = sc.clientHeight || 800
  if (gr) {
    const w = gr.clientWidth
    if (w > 0) vGridWidth.value = w
    if (sc) {
      const top=sc.scrollTop
      const start=Math.max(0,gr.getBoundingClientRect().top-sc.getBoundingClientRect().top+top)
      vGridTop.value=start
      const old=measuredGrid
      const next={key:gridKey.value,cols:gridCols.value,stride:vRowStride.value,start,sc,doc:layoutSelected.value}
      measuredGrid=next
      const anchor=scrollAnchor
      if(!old||old.key!==next.key||!anchor||anchor.id!==listItems.value[anchor.index]?.id) {
        restoredTop=-1
        rememberRow(top)
      }else if((next.doc||old.doc)&&(old.cols!==next.cols||old.sc!==sc||old.doc!==next.doc||
            Math.abs(old.stride-next.stride)>.3||Math.abs(old.start-start)>1)){
        const target=start+(Math.floor(anchor.index/next.cols)+anchor.fraction)*next.stride
        const request=++anchorUpdate
        updateVirtualWindow(target)
        nextTick(()=>{
          if(request!==anchorUpdate||scrollEl.value!==sc||scrollAnchor!==anchor||gridKey.value!==next.key)return
          sc.scrollTop=target
          restoredTop=vLastScrollTop=sc.scrollTop
          updateVirtualWindow(restoredTop)
        })
        return
      }
      vLastScrollTop = top
    }
  }
  updateVirtualWindow(vLastScrollTop)
}
const systemDark = ref(window.matchMedia ? !window.matchMedia('(prefers-color-scheme: light)').matches : true)
const resolvedTheme = computed(() => {
  const t = state.settings.theme || 'dark'
  if (t === 'system') return systemDark.value ? 'dark' : 'light'
  if (t === 'auto_sun') {
    const d = new Date(sunTick.value)
    const mins = d.getHours() * 60 + d.getMinutes()
    return (mins >= 390 && mins < 1110) ? 'light' : 'dark'
  }
  return t
})
const themeIcon = computed(() => resolvedTheme.value === 'light' ? MoonOutline : SunnyOutline)
const countIsPageOnly = computed(() => {
  const s = activeCustomSourceObj.value
  return !!s?.publicList && s.pagination?.mode === 'page' && !s.totalPath
})
const sourcePillStat = computed(() => {
  if (countIsPageOnly.value) return state.loading ? '加载中' : '本页 ' + state.total + ' 张'
  if (blockedByLogin.value) return ''
  if (state.scanLimited) return `前 ${state.scannedPages} 页 · ${listItems.value.length} 张`
  if (normalize(state.q).trim()) return `搜索 · 第 ${state.page} 页`
  if (state.filter === 'video') return `视频 · 第 ${state.page} 页`
  if (state.filter === 'image') return `静态 · 第 ${state.page} 页`
  return Number(state.total || 0).toLocaleString('en-US')
})
const sourcePillTip = computed(() => {
  if (countIsPageOnly.value) return activeSourceLabel.value + ' · 接口仅返回当前页，未提供总数'
  if (blockedByLogin.value) return activeSourceLabel.value + ' · 登录后查看'
  const count = Number(state.total || 0).toLocaleString('en-US')
  return `${activeSourceLabel.value} · 共 ${count} 张 · 第 ${state.page} / ${Math.max(1, state.pages)} 页（点击切换壁纸源）`
})
const activeCustomTheme = computed(() => {
  const sk = state.settings.skin || 'obsidian'
  if (SKINS.some((s) => s.key === sk)) return null
  const cid = sk.startsWith('custom:') ? sk.slice(7) : sk
  return customThemes.value.find((t) => t && (t.id === cid || ('custom:' + t.id) === sk)) || null
})
const effectiveSkinKey = computed(() => {
  if (activeCustomTheme.value) {
    const bs = activeCustomTheme.value.baseSkin
    return SKINS.some((s) => s.key === bs) ? bs : 'custom'
  }
  return state.settings.skin || 'obsidian'
})
const shafaActive = computed(() => !layoutV2.value && state.settings.skin === 'shafa')
const shafaLibrary = computed(() => shafaActive.value && state.view === 'library')
const currentSkinDef = computed(() => {
  if (activeCustomTheme.value) {
    const t = activeCustomTheme.value
    return { key: 'custom:' + t.id, ...customLabel(t) }
  }
  return SKINS.find((s) => s.key === state.settings.skin) || SKINS[0]
})
const activeSkinKey = computed(() => state.settings.skin || 'obsidian')
const activeSkinOverride = computed(() => {
  const map = state.settings.themeOverrides
  if (!map || typeof map !== 'object') return {}
  return map[activeSkinKey.value] || {}
})
const hasActiveSkinOverride = computed(() => {
  const ov = activeSkinOverride.value
  return !!(ov && Object.keys(ov).some((k) => ov[k] !== undefined && ov[k] !== ''))
})
const currentMascotKey = computed(() => activeCustomTheme.value ? ('custom_' + activeCustomTheme.value.id) : (state.settings.skin || 'obsidian'))
const themePet = computed(() => petForTheme(activeSkinKey.value, activeCustomTheme.value))
const decorSkin = computed(() => layoutV2.value ? 'obsidian' : themePet.value?.id === '11' ? 'flight' : effectiveSkinKey.value)
const workshopThemes = computed(() => customThemes.value.map(theme => ({
  theme, ...customLabel(theme), pet: petForTheme('', theme)
})))
const originalMascot = computed(() => customMascots.value[currentMascotKey.value] || activeCustomTheme.value?.mascot?.image || '')
const importKey = computed(() => themePet.value?.uploadKey || currentMascotKey.value)
const pickedMascot = computed(() => themePet.value ? customMascots.value[importKey.value] || '' : '')
const mascotSource = computed(() => {
  if (!themePet.value) return 'original'
  const wanted = activeSkinOverride.value.mascotSource
  if (wanted === 'theme' || (wanted === 'picked' && pickedMascot.value)) return wanted
  return originalMascot.value ? 'original' : pickedMascot.value ? 'picked' : 'theme'
})
const currentMascotSrc = computed(() => mascotSource.value === 'theme' ? '' :
  mascotSource.value === 'picked' ? pickedMascot.value : originalMascot.value)
const originalInfo = computed(() => mascotSource.value === 'original' ? activeCustomTheme.value?.mascot : null)
const canSwapPet = computed(() => !!themePet.value && !!(originalMascot.value || pickedMascot.value))
function toggleMascotSource() {
  if (canSwapPet.value) setSkinOverride('mascotSource', currentMascotSrc.value ? 'theme' : originalMascot.value ? 'original' : 'picked')
}
const currentMascotFit = computed(() => activeSkinOverride.value.mascotFit || '')
const currentMascotTitle = computed(() => activeSkinOverride.value.title || originalInfo.value?.title || '')
const currentMascotSub = computed(() => activeSkinOverride.value.sub || '')
const currentMascotSpeech = computed(() => activeSkinOverride.value.speech || originalInfo.value?.speech || '')
const coverStatus = computed(() => {
  const n = state.engine.coveredMonitors?.length
  if (state.engine.pauseReasonCode !== 'covered' || !n || state.engine.userPaused) return ''
  if (nowPlaying.value?.kind !== 'scene' && !nowPlaying.value?.isVideo) return ''
  return n + ' 个屏幕被遮挡 · 已自动暂停'
})
const mascotLiveStatus = computed(() => {
  if (!nowPlaying.value) return '探索画廊 · 待命'
  if (coverStatus.value) return coverStatus.value
  if (nowPlaying.value.kind === 'scene') {
    const nm = nowPlaying.value.title || '互动壁纸'
    return state.engine.paused ? `${nm} · 已暂停` : `${nm} · 桌面交互中`
  }
  if (state.engine.energyPaused || state.engine.maximizedPaused || state.engine.batteryPaused || state.engine.rulePaused) {
    return '已节能暂停'
  }
  if (nowPlaying.value.isVideo) {
    return state.engine.paused ? '视频壁纸 · 已暂停' : `视频壁纸 · ${state.settings.muted ? '静音播放' : '硬解运行中'}`
  }
  return '静态壁纸 · 原生低占'
})
const activeMonitor = computed(() => state.monitors.find((m) => m.primary) || state.monitors[0] || null)
const detailMonitorLabel = computed(() => {
  const m = activeMonitor.value
  if (!m || !m.w || !m.h) return '1920 × 1080 (16:9)'
  const r = m.w / m.h
  const ratio = r > 2.1 ? '21:9' : r > 1.7 ? '16:9' : r > 1.5 ? '16:10' : r > 1.25 ? '4:3' : '竖屏'
  return `${m.w} × ${m.h} (${ratio})`
})
const monitorOptions = computed(() => [
  { label: '全部屏幕（同步）', value: -1 },
  ...state.monitors.map((m) => ({ label: `${m.name} · ${m.w}×${m.h}${m.primary ? ' · 主屏' : ''}`, value: m.index }))
])
const priorityOptions = [
  { label: '低', value: 'idle' },
  { label: '低于正常', value: 'below' },
  { label: '正常', value: 'normal' },
  { label: '高于正常', value: 'above' },
  { label: '高', value: 'high' }
]
const priorityLabel = (v) => ({ idle: '低', below: '低于正常', normal: '正常', above: '高于正常', high: '高' }[v] || v || '正常')
const rulesActionOptions = [
  { label: '暂停壁纸', value: 'pause' },
  { label: '仅静音', value: 'mute' }
]
const rulesProcessOptions = computed(() => [
  { label: '选择运行中的进程…', value: '' },
  ...rulesProcesses.value.map((p) => ({ label: p, value: p }))
])
const nowPlaying = computed(() => currentItem.value)
const nowStatus = computed(() => {
  if (!nowPlaying.value) return '还没有正在播放的壁纸'
  if (coverStatus.value) return coverStatus.value
  if (nowPlaying.value.kind === 'scene') {
    const fps = Number(state.settings.sceneFps || 30)
    if (state.engine.paused) return `互动壁纸 · 已暂停 · ${fps}fps`
    return `互动壁纸 · 桌面交互中 · ${fps}fps`
  }
  if (!nowPlaying.value.isVideo) return `当前桌面 · 静态壁纸 · ${fitLabel(state.settings.fit)}`
  if (state.engine.energyPaused) return '全屏应用 / 游戏中 · 已自动暂停'
  if (state.engine.maximizedPaused) return '前台窗口最大化 · 已自动暂停'
  if (state.engine.batteryPaused) return '使用电池 · 已自动暂停'
  if (state.engine.rulePaused) return `应用规则 · ${state.engine.ruleExe || ''} 已暂停`
  if (state.engine.autoMuted) return '检测到其他音频 · 已自动静音'
  if (state.engine.paused) return '已手动暂停'
  if (state.engine.muted) return '正在播放 · 静音'
  return '正在播放 · ' + fitLabel(state.settings.fit)
})
const capStatus = computed(() => {
  if (!state.engine.ready || !(state.engine.slots || []).some((s) => s.hasMedia)) return '未设置'
  if (state.engine.paused) return '已暂停'
  if (state.engine.muted) return '静音播放'
  return '运行中'
})
const capDot = computed(() => {
  if (!state.engine.ready || !(state.engine.slots || []).some((s) => s.hasMedia)) return 'off'
  if (state.engine.paused) return 'paused'
  return ''
})
const pageItems = computed(() => {
  const pages = Math.max(1, state.pages)
  const p = Math.max(1, Math.min(pages, state.page))
  const out = new Set([1, pages])
  const start = Math.max(1, p - 1)
  const end = Math.min(pages, p === 1 ? 4 : p + 1)
  for (let i = start; i <= end; i++) out.add(i)
  if (p === 2 && pages >= 4) out.add(4)
  const arr = [...out].sort((a, b) => a - b)
  const res = []
  for (let i = 0; i < arr.length; i++) {
    if (i && arr[i] - arr[i - 1] > 1) res.push('...')
    res.push(arr[i])
  }
  return res
})
const canNextPage = computed(() => !!state.hasMore || state.page < Math.max(1, state.pages))
const detailDescription = computed(() => {
  const it = detailItem.value
  if (!it) return ''
  if (it.provider === 'local') return it.localPath || '本地文件'
  const bits = []
  if (it.rw) bits.push(`${it.rw} × ${it.rh}`)
  if (it.fileMb) bits.push(it.fileMb)
  bits.push(it.isVideo ? '动态视频' : '静态图片')
  return bits.join(' · ')
})
const topoPicks = computed(() => {
  const seen = new Set()
  const arr = []
  for (const it of [...state.favorites, ...(nowPlaying.value ? [nowPlaying.value] : []), ...state.items, ...state.library]) {
    if (!it || seen.has(it.id)) continue
    seen.add(it.id)
    arr.push(it)
    if (arr.length >= 12) break
  }
  return arr
})
const curPl = computed(() => pl.list[pl.cur] || null)
const spotPool = computed(() => {
  const seen = new Set()
  const arr = []
  for (const it of [...state.favorites, ...state.library, ...state.items]) {
    if (!it || seen.has(it.id)) continue
    seen.add(it.id)
    arr.push(it)
  }
  return arr
})
const spotItems = computed(() => {
  const q = normalize(spotQ.value).trim()
  return spotPool.value.filter((it) => !q || [it.title, it.typeName, it.rw + '×' + it.rh, ...(it.labels || [])].some((v) => normalize(v).includes(q))).slice(0, 40)
})
const ambientStyle = computed(() => {
  const skin = state.settings.skin || 'obsidian'
  if (resolvedTheme.value === 'light' && skin !== 'obsidian' && skin !== 'aurora') return {}
  const source = hoverItem.value || heroItem.value || nowPlaying.value
  const src = thumbSrc(source) || previewSrc(source)
  return src ? { '--ambient': `url("${src}")` } : {}
})
const detailIndex = computed(() => {
  if (!detailItem.value) return -1
  return detailList.value.findIndex((x) => x.id === detailItem.value.id)
})
const detailHasPrev = computed(() => detailIndex.value > 0)
const detailHasNext = computed(() => detailIndex.value >= 0 && detailIndex.value < detailList.value.length - 1)
const detailFilter = computed(() => {
  const s = detailDraft
  const bright = Math.max(0.05, 1 + Number(s.brightness || 0) / 100)
  const contrast = Math.max(0.05, 1 + Number(s.contrast || 0) / 100)
  const sat = Math.max(0.05, 1 + Number(s.saturation || 0) / 100)
  return {
    filter: `brightness(${bright}) contrast(${contrast}) saturate(${sat}) hue-rotate(${Number(s.hue || 0)}deg)`,
    transform: 'translateZ(0)'
  }
})
const ctxItems = computed(() => {
  const it = ctx.item
  if (!it) return []
  const items = [
    { key: 'apply', label: '设为壁纸（全部屏幕）' },
    { key: 'detail', label: '打开详情与调参' },
    { key: 'fav', label: isFav(it) ? '取消收藏' : '收藏这张壁纸' },
    { key: 'playlist', label: '加入当前播放列表' },
    { key: 'download', label: '保存到本地' }
  ]
  if (it.localPath) items.push({ key: 'reveal', label: '在文件夹中显示' })
  if (state.view === 'library' && !it.builtinWallpaper) {
    if (selectingLibrary.value) return [
      { key: 'multi', label: selectedKeys.value.has(libraryKey(it)) ? '取消选择这张' : '选中这张' },
      ...(selectedRows.value.length ? [{ key: 'remove-selected', label: '移除选中的 ' + selectedRows.value.length + ' 张', danger: true }] : [])
    ]
    items.push({ key: 'multi', label: '多选' })
  }
  if (!it.builtinWallpaper && (state.view === 'library' || state.library.some(row => libraryKey(it) === libraryKey(row)))) {
    items.push({ key: 'remove', label: '仅从本地库移除', danger: true })
    if (it.localPath && !it.missing) items.push({ key: 'remove-trash', label: '移除并移入回收站', danger: true })
  }
  const monitors = [...state.monitors].sort((a, b) => Number(b.primary) - Number(a.primary))
  return [
    items[0],
    ...(monitors.length > 1 ? monitors.map((m) => ({
      key: 'apply-monitor',
      monitor: m.index,
      label: `设到 ${m.name}${m.primary ? '（主屏）' : ''}`
    })) : []),
    { key: 'div1', divider: true },
    ...items.slice(1, 4),
    { key: 'div2', divider: true },
    ...items.slice(4)
  ]
})

const favIdSet = computed(() => {
  const s = new Set()
  for (const x of state.favorites) if (x && x.id) s.add(x.id)
  return s
})
const activeKeySet = computed(() => {
  const s = new Set()
  if (currentItem.value) {
    if (currentItem.value.id) s.add(currentItem.value.id)
    if (currentItem.value.localPath) s.add(currentItem.value.localPath)
  }
  const cur = state.settings.current || {}
  for (const v of Object.values(cur)) {
    if (!v) continue
    if (v.id) s.add(v.id)
    if (v.localPath) s.add(v.localPath)
  }
  return s
})
function isFav(it) { return !!it && favIdSet.value.has(it.id) }
function allowInlineVideo(it) {
  if (!it || !it.isVideo) return false
  if (it.localPath && (fileSizeMb(it) > 250 || isUnsupportedBrowserVideo(it))) return false
  return true
}
function displayTitle(it) {
  if (!it) return '4K 精选壁纸'
  return friendlyMediaTitle(it, -1)
}
function isActiveItem(it) {
  if (!it) return false
  return activeKeySet.value.has(it.id) || (!!it.localPath && activeKeySet.value.has(it.localPath))
}
function foundItemByPath(path) {
  if (!path) return null
  const pools = [state.items, state.favorites, state.library]
  for (const pool of pools) for (const it of pool) if (it && it.localPath === path) return it
  for (const pool of pools) for (const it of pool) if (it && it.localPath && normalize(it.localPath) === normalize(path)) return it
  return null
}
function monitorItem(m) {
  if (!m) return null
  const cur = state.settings.current && state.settings.current[m.device]
  if (cur) {
    const all = [...state.favorites, ...state.library, ...state.items]
    const hit = all.find((x) => x && (x.id === cur.id || (cur.localPath && x.localPath === cur.localPath)))
    if (hit) return hit
    if (cur.thumb || cur.preview || cur.localPath) return cur
  }
  return nowPlaying.value || state.library[0] || state.items[0] || null
}
const CUSTOM_THEME_VARS = [
  '--bg', '--bg-2', '--panel', '--panel-2', '--panel-3', '--text', '--sub', '--dim', '--line', '--line-2',
  '--glass', '--glass-border', '--skin-btn-bg', '--skin-btn-fg', '--radius', '--radius-panel', '--radius-sm',
  '--island-r-top', '--island-r-side', '--island-r-main',
  '--ct-app-bg', '--ct-panel-blur', '--ct-panel-opacity', '--ct-border-w', '--ct-border-style', '--ct-shadow',
  '--ct-font-family', '--ct-font-scale'
]
function sanitizeCustomCss(raw) {
  let css = String(raw || '').slice(0, 20000)
  css = css.replace(/<\s*\/?\s*script[\s\S]*?>/gi, '')
  css = css.replace(/@import\b[^;\n]*;?/gi, '')
  css = css.replace(/javascript\s*:/gi, '')
  css = css.replace(/expression\s*\(/gi, '')
  css = css.replace(/behavior\s*:/gi, '')
  css = css.replace(/url\s*\(\s*['"]?\s*data\s*:\s*text\/html/gi, 'url(about:blank')
  return css
}
function ensureCustomStyleEl() {
  let el = document.getElementById('cc-custom-theme')
  if (!el) {
    el = document.createElement('style')
    el.id = 'cc-custom-theme'
    document.head.appendChild(el)
  }
  return el
}
function parseHexRgb(hex, fallback = [143, 150, 163]) {
  const m = String(hex || '').trim().match(/^#([0-9a-f]{6})$/i)
  if (!m) return fallback
  return [parseInt(m[1].slice(0, 2), 16), parseInt(m[1].slice(2, 4), 16), parseInt(m[1].slice(4, 6), 16)]
}
function currentSkinDefaultAccents() {
  const dark = resolvedTheme.value === 'dark'
  const ct = activeCustomTheme.value || currentSkinDef.value.palette
  if (ct) {
    const pal = (dark ? ct.dark : ct.light) || ct.light || ct.dark || {}
    return { accent: pal.accent || '#ec4899', second: pal.accent2 || pal.accent || '#f472b6' }
  }
  const skin = SKINS.some((s) => s.key === state.settings.skin) ? state.settings.skin : 'obsidian'
  const acc = ACCENTS.find((a) => a.value === state.settings.accent) || ACCENTS[0]
  const skinDef = SKINS.find((s) => s.key === skin) || SKINS[0]
  return {
    accent: skin === 'obsidian' ? acc.value : (!dark && skinDef.lightAccent ? skinDef.lightAccent : skinDef.accent),
    second: skin === 'obsidian' ? acc.second : (!dark && skinDef.lightSecond ? skinDef.lightSecond : skinDef.second)
  }
}
const activeAccentHex = computed(() => activeSkinOverride.value.accent || currentSkinDefaultAccents().accent)
const activeAccent2Hex = computed(() => activeSkinOverride.value.accent2 || currentSkinDefaultAccents().second)
const activeFxIntensity = computed(() => {
  const ov = activeSkinOverride.value
  if (ov && Number.isFinite(Number(ov.fxIntensity))) return Math.max(0, Math.min(100, Number(ov.fxIntensity)))
  return Number.isFinite(Number(state.settings.fxIntensity)) ? Math.max(0, Math.min(100, Number(state.settings.fxIntensity))) : 70
})
const activeClickFx = computed(() => activeSkinOverride.value.clickFx || 'ripple')

function setSkinOverride(key, val, sk = activeSkinKey.value) {
  if (!state.settings.themeOverrides || typeof state.settings.themeOverrides !== 'object') {
    state.settings.themeOverrides = {}
  }
  const cur = Object.assign({}, state.settings.themeOverrides[sk] || {})
  if (val === '' || val === null || val === undefined) delete cur[key]
  else cur[key] = val
  if (Object.keys(cur).length) state.settings.themeOverrides[sk] = cur
  else delete state.settings.themeOverrides[sk]
  if (['accent', 'accent2', 'fxIntensity', 'clickFx'].includes(key)) applyTheme()
  scheduleSave()
}
function resetSkinOverride() {
  const sk = activeSkinKey.value
  if (state.settings.themeOverrides && state.settings.themeOverrides[sk]) {
    delete state.settings.themeOverrides[sk]
  }
  if (themePet.value) {
    if (canSwapPet.value) setSkinOverride('mascotSource', 'theme')
  } else if (customMascots.value[currentMascotKey.value]) {
    clearMascot()
  }
  applyTheme()
  scheduleSave()
  toast('已恢复当前主题默认配置', 'ok')
}
function applyTheme() {
  const dark = resolvedTheme.value === 'dark'
  document.documentElement.dataset.theme = dark ? 'dark' : 'light'
  const ov = activeSkinOverride.value || {}
  const intensity = activeFxIntensity.value
  const fx = intensity <= 0 ? 'off' : intensity < 45 ? 'lite' : 'full'
  if (state.settings.fx !== fx) state.settings.fx = fx
  document.documentElement.dataset.fx = fx
  const acc = ACCENTS.find((a) => a.value === state.settings.accent) || ACCENTS[0]
  if (state.settings.accent !== acc.value) state.settings.accent = acc.value
  document.documentElement.toggleAttribute('data-shafa', shafaActive.value)
  const root = document.documentElement.style
  for (const v of CUSTOM_THEME_VARS) root.removeProperty(v)
  const styleEl = ensureCustomStyleEl()
  if(layoutV2.value){
    // Unmount classic skin selectors while V2 owns the shell and body teleports.
    document.documentElement.dataset.skin='layout'
    document.documentElement.removeAttribute('data-card-hover')
    styleEl.textContent=''
    for(const [key,val] of Object.entries(layoutTokens.value||{}))if(key.startsWith('--'))root.setProperty(key,val)
    root.setProperty('--fx-intensity',String(intensity/100))
    document.documentElement.dataset.fxZero=intensity<=0?'1':'0'
    send({cmd:'theme_sync',dark})
    return
  }
  const ct = activeCustomTheme.value || currentSkinDef.value.palette
  if (ct) {
    const base = ct.layout === 'flat' ? 'obsidian' : (SKINS.some((s) => s.key === ct.baseSkin) && ct.baseSkin !== 'obsidian' ? ct.baseSkin : 'custom')
    document.documentElement.dataset.skin = base
    const pal = (dark ? ct.dark : ct.light) || ct.light || ct.dark || {}
    const accent = ov.accent || pal.accent || '#ec4899'
    const accent2 = ov.accent2 || pal.accent2 || accent
    const [r, g, b] = parseHexRgb(accent)
    root.setProperty('--accent', accent)
    root.setProperty('--accent-2', accent2)
    root.setProperty('--accent-soft', `rgba(${r}, ${g}, ${b}, ${dark ? 0.16 : 0.14})`)
    const panelVal = pal.panel || (dark ? '#1b1d2b' : '#ffffff')
    const subVal = pal.sub || (dark ? '#b8c2dc' : '#4a5568')
    const lineVal = pal.line || `rgba(${r}, ${g}, ${b}, ${dark ? 0.24 : 0.20})`
    if (pal.bg) root.setProperty('--bg', pal.bg)
    if (pal.bg2) root.setProperty('--bg-2', pal.bg2)
    root.setProperty('--panel', panelVal)
    if (pal.panel2) root.setProperty('--panel-2', pal.panel2)
    if (pal.panel3) root.setProperty('--panel-3', pal.panel3)
    if (pal.text) root.setProperty('--text', pal.text)
    root.setProperty('--sub', subVal)
    root.setProperty('--dim', pal.dim || `color-mix(in srgb, ${subVal} 78%, ${panelVal})`)
    root.setProperty('--line', lineVal)
    root.setProperty('--line-2', `color-mix(in srgb, ${accent} 36%, ${lineVal})`)
    root.setProperty('--glass', `color-mix(in srgb, ${panelVal} ${dark ? '90%' : '94%'}, transparent)`)
    root.setProperty('--glass-border', `color-mix(in srgb, ${accent} 42%, ${lineVal})`)
    if (pal.btnBg) root.setProperty('--skin-btn-bg', pal.btnBg)
    if (pal.btnFg) root.setProperty('--skin-btn-fg', pal.btnFg)
    if (ct.radius) {
      if (ct.radius.card != null) root.setProperty('--radius', `${Number(ct.radius.card)}px`)
      if (ct.radius.panel != null) {
        const pr = `${Number(ct.radius.panel)}px`
        root.setProperty('--radius-panel', pr)
        root.setProperty('--island-r-top', pr)
        root.setProperty('--island-r-side', pr)
        root.setProperty('--island-r-main', pr)
      }
      if (ct.radius.button != null) root.setProperty('--radius-sm', `${Math.min(24, Number(ct.radius.button))}px`)
    }
    if (ct.bg && typeof ct.bg === 'object') {
      const bgBase = pal.bg || (dark ? '#11131a' : '#f7f8fa')
      if (ct.bg.mode === 'gradient') {
        root.setProperty('--ct-app-bg', `linear-gradient(${Number(ct.bg.angle || 135)}deg, ${bgBase}, ${ct.bg.color2 || pal.bg2 || accent2})`)
      } else if (ct.bg.mode === 'image' && ct.bg.image) {
        root.setProperty('--ct-app-bg', `url("${ct.bg.image}") center/cover fixed no-repeat`)
      }
    }
    if (ct.surface && typeof ct.surface === 'object') {
      if (ct.surface.blur != null) root.setProperty('--ct-panel-blur', `${Math.max(0, Math.min(36, Number(ct.surface.blur)))}px`)
      if (ct.surface.opacity != null) {
        const op = Math.max(55, Math.min(100, Number(ct.surface.opacity)))
        root.setProperty('--glass', `color-mix(in srgb, ${panelVal} ${op}%, transparent)`)
      }
      if (ct.surface.borderWidth != null) root.setProperty('--ct-border-w', `${Math.max(0, Math.min(3, Number(ct.surface.borderWidth)))}px`)
      if (ct.surface.borderStyle) root.setProperty('--ct-border-style', String(ct.surface.borderStyle))
    }
    if (ct.font && typeof ct.font === 'object') {
      const fMap = {
        system: '"Segoe UI Variable", "Microsoft YaHei UI", sans-serif',
        editorial: 'Georgia, "Songti SC", "SimSun", serif',
        rounded: '"PingFang SC", "YouYuan", "Microsoft YaHei UI", sans-serif',
        mono: 'Consolas, "Cascadia Mono", monospace'
      }
      if (ct.font.preset && fMap[ct.font.preset]) root.setProperty('--ct-font-family', fMap[ct.font.preset])
      if (ct.font.scale) root.setProperty('--ct-font-scale', String(Math.max(92, Math.min(112, Number(ct.font.scale))) / 100))
    }
    document.documentElement.dataset.cardHover = ct.cardHover || 'lift'
    styleEl.textContent = sanitizeCustomCss(ct.customCss || '')
  } else {
    document.documentElement.removeAttribute('data-card-hover')
    const skin = SKINS.some((s) => s.key === state.settings.skin) ? state.settings.skin : 'obsidian'
    if (mascotReady.value && state.settings.skin !== skin) state.settings.skin = skin
    const skinDef = SKINS.find((s) => s.key === skin) || SKINS[0]
    const baseAcc = skin === 'obsidian' ? acc.value : (!dark && skinDef.lightAccent ? skinDef.lightAccent : skinDef.accent)
    const baseAcc2 = skin === 'obsidian' ? acc.second : (!dark && skinDef.lightSecond ? skinDef.lightSecond : skinDef.second)
    const palette = ov.accent || baseAcc
    const palette2 = ov.accent2 || baseAcc2
    document.documentElement.dataset.skin = skin
    const [r, g, b] = parseHexRgb(palette)
    root.setProperty('--accent', palette)
    root.setProperty('--accent-2', palette2)
    root.setProperty('--accent-soft', `rgba(${r}, ${g}, ${b}, ${dark ? 0.14 : 0.16})`)
    styleEl.textContent = ''
  }
  root.setProperty('--fx-intensity', String(intensity / 100))
  document.documentElement.dataset.fxZero = intensity <= 0 ? '1' : '0'
  send({ cmd: 'theme_sync', dark })
}
watch(layoutTokens,(next,old)=>{
  for(const k of Object.keys(old||{}))if(k.startsWith('--'))document.documentElement.style.removeProperty(k)
  applyTheme()
})
function fillStyle(v, min, max) {
  const p = Math.max(0, Math.min(100, ((Number(v) - min) / (max - min)) * 100))
  return { '--fill': p + '%' }
}

/* ───────────────────────── bridge ───────────────────────── */
function send(obj) {
  if (['next', 'prev', 'random'].includes(obj.cmd) || (obj.cmd === 'ctl' && obj.op === 'stop')) {
    cancelPendingApplies()
    applyState.active = false
  }
  const w = window.chrome && window.chrome.webview
  if (w) { w.postMessage(JSON.stringify(obj)); return }
  mockHandle(obj)
}

const MOCK_ITEMS = Array.from({ length: 12 }, (_, i) => {
  const video = i % 5 === 1
  return {
    id: 'mock' + i, provider: 'wallhaven', kind: 'home', typeName: 'Wallhaven 4K', title: `绝美 4K 风景壁纸 #${i + 1}`,
    isVideo: video, video: video ? '' : '',
    thumb: `https://picsum.photos/seed/cw${i}/760/480`, preview: `https://picsum.photos/seed/cw${i}/1800/1100`,
    rw: 3840, rh: 2160, fileMb: '12.6 MB', labels: ['4K', '风景', '极简'], type: 1
  }
})

const MOCK_BOOT = {
  type: 'boot',
  settings: {
    theme: 'dark', accent: '#8f96a3', accentAuto: false, skin: 'obsidian', staticBackground: false, activeSource: 'wallhaven', disabledSources: [], themeOverrides: {}, fx: 'full', fxIntensity: 70, volume: 55, muted: false, energySave: true,
    maximizedPause: false, smartCover: true, batteryPause: true, autoMuteOther: true, fit: 'cover', speed: 1, brightness: 0, contrast: 0,
    saturation: 0, hue: 0, autostart: false, webviewSleep: true, webviewSleepDelay: 10, sceneInteractive: true, sceneFps: 30, autoCheckUpdate: true, skippedVersion: '', priority: 'normal', closeToTray: true, downloadDir: '',
    previewAuto: 'hover', columns: 4, interval: 30, playlistId: '', rules: [], playlists: [], favorites: [], current: {}, userPaused: false
  },
  customMascots: {},
  customThemes: [],
  customSources: [],
  scenes: [
    { id: 'aurora-clock', name: '极光天气时钟', author: '爬爬壁纸官方', version: '1.0.0', builtin: true, features: ['pointer','time','weather'], properties: [] },
    { id: 'canvas-fx', name: '底图互动特效画布', author: '爬爬壁纸官方', version: '1.0.0', builtin: true, features: ['pointer','time','weather'], properties: [] }
  ],
  library: [], monitors: [{ index: 0, x: 0, y: 0, w: 2560, h: 1440, primary: true, device: '\\\\.\\DISPLAY1', name: '显示器 1' }],
  engine: { ready: true, paused: false, userPaused: false, energyPaused: false, autoMuted: false, muted: false, volume: 55, slots: [{ monitor: 0, hasMedia: false, attached: true }] },
  version: '0.1.2', buildCommit: 'dev', buildTime: '2026-12-27 17:29',
  releaseInfo: {title: '云窗桌面', summary:'社区构建',notes:[]},
  appDir: '示例数据目录（模拟）', downloadDir: ''
}

function mockHandle(msg) {
  if (msg.cmd === 'boot') {
    isMock.value = true
    onEvent(JSON.parse(JSON.stringify(MOCK_BOOT)))
    onEvent({ type: 'perf_tick', workingSetMb: 54.2, privateMb: 41.8, mode: 'static', paused: false, sceneFps: 30 })
    state.loading = false
    state.items = JSON.parse(JSON.stringify(MOCK_ITEMS))
  } else if (msg.cmd === 'trim_memory') {
    onEvent({ type: 'perf_tick', workingSetMb: 38.4, privateMb: 29.6, mode: perf.mode || 'static', paused: perf.paused, sceneFps: perf.sceneFps })
    toast('已整理空闲内存，现在仅占 38 MB', 'ok')
  } else if (msg.cmd === 'page') {
    state.loading = false
    state.items = JSON.parse(JSON.stringify(MOCK_ITEMS))
  } else if (msg.cmd === 'apply') {
    applyState.active = true
    const item = msg.item
    currentItem.value = item
    Object.assign(applyState, { id: item.id, title: displayTitle(item), percent: 38, stage: '正在下载壁纸文件…' })
    setTimeout(() => {
      if (!matchesApply({ reqId: msg.reqId, id: item.id })) return
      state.engine.paused = false
      state.engine.slots = [{ monitor: 0, hasMedia: true, path: item.localPath || item.thumb, attached: true }]
      onEvent({ type: 'apply_done', ok: true, reqId: msg.reqId, id: item.id, item, monitor: msg.monitor })
    }, 650)
  } else if (msg.cmd === 'ctl') {
    if (msg.op === 'volume') {
      state.settings.volume = state.engine.volume = Number(msg.val)
      if (msg.unmute) state.settings.muted = state.engine.muted = false
    }
    if (msg.op === 'muted') { state.settings.muted = !!msg.val; state.engine.muted = !!msg.val }
    if (msg.op === 'toggle') { state.engine.userPaused = !state.engine.userPaused; state.engine.paused = state.engine.userPaused }
    if (msg.op === 'fit') state.settings.fit = msg.val
    if (['speed', 'brightness', 'contrast', 'saturation', 'hue'].includes(msg.op)) state.settings[msg.op] = Number(msg.val)
    if (msg.op === 'energy') state.settings.energySave = !!msg.val
    if (msg.op === 'smartcover') state.settings.smartCover = !!msg.val
    if (msg.op === 'maxpause') state.settings.maximizedPause = !!msg.val
    if (msg.op === 'battery') state.settings.batteryPause = !!msg.val
    if (msg.op === 'automute') { state.settings.autoMuteOther = !!msg.val; if (!msg.val) state.engine.autoMuted = false }
    if (msg.op === 'stop') { currentItem.value = null; state.engine.slots = [{ monitor: 0, hasMedia: false, attached: true }] }
  } else if (msg.cmd === 'save_settings') {
    Object.assign(state.settings, msg.settings)
    applyTheme()
  } else if (msg.cmd === 'fav') {
    const item = msg.item
    if (isFav(item)) state.favorites = state.favorites.filter((x) => x.id !== item.id)
    else state.favorites = [item, ...state.favorites]
    state.settings.favorites = state.favorites
  } else if (msg.cmd === 'desktop_icons') {
    onEvent({ type: 'desktop_icons', visible: msg.visible ?? desktopIcons.value ?? true })
  } else if (msg.cmd === 'finish_welcome') {
    if (typeof msg.visible === 'boolean') desktopIcons.value = msg.visible
  } else if (msg.cmd === 'library_remove') {
    const keys = new Set(msg.items.map(it => libraryKey({ id: it.id, localPath: it.path })))
    state.library = state.library.filter(row => !keys.has(libraryKey(row)))
  } else if (msg.cmd === 'cache_preview') {
    toast('预览模式不会读取磁盘，请在客户端管理缓存', 'info')
  } else if (msg.cmd === 'library_clean_missing') {
    const before = state.library.length
    state.library = state.library.filter((x) => !x || !x.missing)
    toast(`已清理 ${before - state.library.length} 条失效壁纸记录`, 'ok')
  } else if (msg.cmd === 'download_url') {
    toast('已加入直链下载队列…', 'ok')
  } else if (msg.cmd === 'mascot_set_data') {
    const k = msg.skin || currentMascotKey.value
    const next = Object.assign({}, customMascots.value)
    next[k] = msg.dataUrl || `data:image/png;base64,${msg.base64 || ''}`
    onEvent({ type: 'mascots', customMascots: next })
    toast('已更换左下角自定义角色图', 'ok')
  } else if (msg.cmd === 'mascot_clear') {
    const k = msg.skin || currentMascotKey.value
    const next = Object.assign({}, customMascots.value)
    delete next[k]
    onEvent({ type: 'mascots', customMascots: next })
    toast('已恢复内置矢量小角色', 'ok')
  } else if (msg.cmd === 'theme_save') {
    const t = JSON.parse(JSON.stringify(msg.theme || {}))
    if (t.id) {
      const arr = customThemes.value.filter((x) => x.id !== t.id)
      arr.unshift(t)
      onEvent({ type: 'themes', customThemes: arr })
      onEvent({ type: 'theme_saved', id: t.id })
      toast(`自定义主题「${customLabel(t).name}」已保存`, 'ok')
    }
  } else if (msg.cmd === 'theme_delete') {
    const arr = customThemes.value.filter((x) => x.id !== msg.id)
    onEvent({ type: 'themes', customThemes: arr })
    toast('已删除自定义主题', 'ok')
  } else if (msg.cmd === 'theme_export' || msg.cmd === 'source_export') {
    toast('网页预览模式：已复制模板 JSON 到剪贴板', 'ok')
    if (msg.content) navigator.clipboard?.writeText(msg.content).catch(() => {})
  } else if (msg.cmd === 'source_save') {
    const s = JSON.parse(JSON.stringify(msg.source || {}))
    if (s.id) {
      const arr = customSources.value.filter((x) => x.id !== s.id)
      arr.unshift(s)
      onEvent({ type: 'sources', customSources: arr })
      toast(`壁纸源「${s.name || s.id}」已保存`, 'ok')
    }
  } else if (msg.cmd === 'source_delete') {
    const removedIds = msg.ids || [msg.id]
    const arr = customSources.value.filter((x) => !removedIds.includes(x.id))
    onEvent({ type: 'sources', customSources: arr, removedIds })
    toast('已删除 ' + removedIds.length + ' 个自定义壁纸源', 'ok')
  } else if (msg.cmd === 'source_test') {
    const s = msg.source || {}
    onEvent({ type: 'source_test', id: s.id || 'custom', ok: true, count: 12, samples: ['4K 风景', '极简星空', '二次元精选'] })
  } else if (msg.cmd === 'diagnostics') {
    onEvent({ type: 'diagnostics', data: { workerw: '0x0', workerClass: 'WorkerW', progman: '0x0', monitorCount: 1, slotCount: 1, slots: [{ monitor: 0, videoCodec: 'hevc', hwdec: 'd3d11va', fps: 60, path: 'mock', attached: true, isVideo: false }] } })
  } else if (msg.cmd === 'list_processes') {
    onEvent({ type: 'processes', items: ['chrome.exe', 'explorer.exe', 'game.exe', 'Code.exe', 'QQ.exe', 'potplayer.exe'] })
  } else if (msg.cmd === 'download') {
    toast('开始下载壁纸文件…', 'info')
  } else if (msg.cmd === 'scene_save') {
    onEvent({ type: 'scene_saved', ok: true, reqId: msg.reqId, sceneId: msg.scene.id })
  } else if (msg.cmd === 'scene_apply') {
    const sc = scenesList.value.find((s) => s.id === msg.sceneId)
    if (sc) {
      const it = { id: 'scene:' + sc.id, kind: 'scene', provider: 'scene', sceneId: sc.id, title: sc.name, typeName: '互动壁纸', thumb: sc.thumbUrl || '', preview: sc.thumbUrl || '', isVideo: false }
      currentItem.value = it
      state.engine.paused = false
      state.engine.slots = [{ monitor: 0, mode: 'scene', sceneId: sc.id, hasMedia: false, attached: true }]
      onEvent({ type: 'engine', state: state.engine })
      toast(`互动壁纸「${sc.name}」已应用到桌面`, 'ok')
    }
  } else if (msg.cmd === 'check_update') {
    onEvent({ type: 'update_status', status: 'latest', currentVersion: state.version, message: `当前已是最新版 v${state.version}` })
  } else if (msg.cmd === 'skip_update_version') {
    state.settings.skippedVersion = msg.version || ''
    modal.update = false
    toast(`已跳过版本 v${msg.version || ''}`, 'info')
  } else if (msg.cmd === 'window') {
    if (msg.op === 'close') toast('这是网页预览模式，真实窗口由爬爬壁纸托管', 'info')
  }
}

function onEvent(ev) {
  if (!ev || !ev.type) return
  switch (ev.type) {
    case 'boot': {
      state.windowMaximized=!!ev.maximized
      mascotReady.value = !!ev.customMascots && Array.isArray(ev.customThemes)
      state.booted = true
      state.isMock = false
      state.edition = 'public'
      state.officialBuild = ev.officialBuild === true
      state.storeBuild = ev.storeBuild === true
      state.appName = ev.appName || (state.officialBuild ? '爬爬壁纸' : '云窗桌面')
      state.settings = Object.assign({}, state.settings, ev.settings || {})
      state.favorites = [...(state.settings.favorites || [])]
      if (Array.isArray(ev.library)) state.library = ev.library
      state.monitors = ev.monitors || []
      state.engine = Object.assign({}, state.engine, ev.engine || {})
      if (ev.customMascots) customMascots.value = ev.customMascots
      if (Array.isArray(ev.customThemes)) customThemes.value = ev.customThemes
      if (Array.isArray(ev.customSources)) customSources.value = ev.customSources
      if (Array.isArray(ev.scenes)) scenesList.value = ev.scenes
      state.version = ev.version || '0.1.2'
      officialOrigin.value = /^https:\/\/[a-z0-9.-]+\.[a-z]{2,}$/.test(ev.officialOrigin || '') ? ev.officialOrigin : ''
      releaseChannel.value = ['stable','beta','dev'].includes(ev.releaseChannel) ? ev.releaseChannel : ''
      const ri = ev.releaseInfo && typeof ev.releaseInfo === 'object' ? ev.releaseInfo : {}
      state.buildInfo = {
        commit: String(ev.buildCommit || '').trim(),
        buildTime: String(ev.buildTime || '').trim(),
        title: String(ri.title || `${state.appName} v${state.version} 更新说明`),
        summary: String(ri.summary || ''),
        notes: Array.isArray(ri.notes) ? ri.notes.filter(Boolean).map(String) : []
      }
      if (!releaseChannel.value) clearPortal()
      if (!updateState.syncedAt && !updateState.checking)
        updateState.statusText = state.storeBuild ? '应用由 Microsoft Store 更新' : releaseChannel.value ? '尚未检查' : '此构建不连接官方更新服务'
      welcomeOpen.value = ev.welcomePending === true
      const askUsage = state.officialBuild && !!releaseChannel.value && ev.usageChoiceNeeded === true
      needsUsageChoice.value = askUsage && !usagePromptHandled
      state.appDir = ev.appDir || ''
      state.downloadDir = ev.downloadDir || state.settings.downloadDir || ''
      const cur = state.settings.current || {}
      const vals = Object.values(cur)
      if (vals.length) currentItem.value = vals[0]
      else {
        const sceneSlot = (state.engine.slots || []).find((s) => s.mode === 'scene' && s.sceneId)
        if (sceneSlot) {
          const sc = scenesList.value.find((x) => x.id === sceneSlot.sceneId)
          currentItem.value = {
            id: 'scene:' + sceneSlot.sceneId, kind: 'scene', provider: 'scene', sceneId: sceneSlot.sceneId,
            title: sc ? sc.name : sceneSlot.sceneId, typeName: '互动壁纸',
            thumb: (sc && sc.thumbUrl) || '', preview: (sc && sc.thumbUrl) || '', isVideo: false
          }
        } else {
          const slot = (state.engine.slots || []).find((s) => s.hasMedia && s.path)
          if (slot) { const found = foundItemByPath(slot.path); if (found) currentItem.value = found }
        }
      }
      applyTheme()
      resetDynamicSourceControls(activeCustomSourceObj.value)
      const cached = Array.isArray(ev.homeCache) ? ev.homeCache : []
      if (cached.length) {
        state.items = cached
        state.page = 1
        state.loading = false
        state.total = Math.max(state.total, cached.length)
      }
      // Items 14, 15, 22 & 23: restore saved browse session & undo record without unwanted online refresh
      // Custom sources arrive in boot_extras. Do not request a fallback provider in the meantime.
      deferredGallery = !state.settings.activeSource || activeSourceId.value === state.settings.activeSource || ev.customSources?.length
        ? null : { id: state.settings.activeSource, page: Math.max(1, Number(ev.uiSession?.page || 1)) }
      const sess = ev.uiSession && typeof ev.uiSession === 'object' ? ev.uiSession : null
      if (sess) {
        try {
          for (const [key, value] of Object.entries(sess.creatorDrafts || {})) {
            if (key.startsWith('ccwall_code_draft_v1:') && typeof value === 'string' && sessionStorage.getItem(key) === null)
              sessionStorage.setItem(key, value)
          }
        } catch { toast('草稿恢复空间不足，请先检查草稿', 'error') }
        if (sess.previousItem && typeof sess.previousItem === 'object') previousItem.value = sess.previousItem
        if (sess.view && ['discover', 'creator', 'favorites', 'library'].includes(sess.view)) state.view = sess.view
        if (typeof sess.q === 'string') state.q = sess.q
        if (typeof sess.filter === 'string') state.filter = sess.filter
        if (typeof sess.catId === 'string') activeCustomCatId.value = sess.catId
        const targetPage = Math.max(1, Number(sess.page || 1))
        const restoreScroll = Number(sess.scrollTop || 0)
        pendingRestoreScroll = restoreScroll > 0 ? restoreScroll : 0
        if (state.view === 'discover') {
          if (!deferredGallery) loadPage(targetPage, false, cached.length > 0 && targetPage === 1 && !state.q)
          if (pendingRestoreScroll > 0 && cached.length > 0) {
            nextTick(() => requestAnimationFrame(() => {
              const sc = scrollEl.value || document.querySelector('.scroll')
              if (sc && pendingRestoreScroll > 0) sc.scrollTop = pendingRestoreScroll
            }))
          }
        } else {
          state.loading = false
          if (pendingRestoreScroll > 0) {
            nextTick(() => requestAnimationFrame(() => {
              const sc = scrollEl.value || document.querySelector('.scroll')
              if (sc && pendingRestoreScroll > 0) {
                sc.scrollTop = pendingRestoreScroll
                pendingRestoreScroll = 0
              }
            }))
          }
        }
      } else if (deferredGallery) {
        state.loading = true
      } else if (cached.length > 0) {
        // Defer online refresh slightly when cached first screen is already ready so T2 interactive fires immediately
        setTimeout(() => loadPage(1, false, true), 120)
      } else {
        loadPage(1, false, false)
      }
      // Item 09: emit ui_interactive telemetry once navigation & first screen are mounted
      nextTick(() => requestAnimationFrame(() => send({ cmd: 'ui_interactive' })))
      break
    }
    case 'boot_extras': {
      mascotReady.value = true
      if (Array.isArray(ev.library)) state.library = ev.library
      if (ev.customMascots) customMascots.value = ev.customMascots
      if (Array.isArray(ev.customThemes)) customThemes.value = ev.customThemes
      if (Array.isArray(ev.customSources)) customSources.value = ev.customSources
      if (Array.isArray(ev.scenes)) scenesList.value = ev.scenes
      applyTheme()
      resetDynamicSourceControls(activeCustomSourceObj.value)
      if (deferredGallery && deferredGallery.id === state.settings.activeSource && state.view === 'discover') {
        loadPage(deferredGallery.page)
      }
      deferredGallery = null
      break
    }
    case 'source_status': {
      if (!statusReq || ev.reqId !== statusReq || ev.id !== activeSourceId.value || !separateStatus.value) return
      clearTimeout(statusTimeout)
      statusReq = ''
      lastSync = Date.now()
      if (ev.authFailed) expireStatus()
      else sourceAccess.value = ev.ok && ev.sourceAccount ? ev.sourceAccount : {failed:true}
      break
    }
    case 'source_device':
      sourcePanel.value?.receive(ev)
      if (ev.status === 'ok' && ev.id === activeSourceId.value && state.view === 'discover') {
        clearSourceAccess()
        toast('已授权，正在刷新壁纸源', 'ok')
        loadPage(1)
      }
      break
    case 'page': {
      if (String(ev.reqId) !== String(state.reqId) || (ev.provider && ev.provider !== activeSourceId.value)) return
      pagePending = false
      if (ev.authFailed) expireStatus()
      else if (!separateStatus.value) {
        lastSync = Date.now()
        sourceAccess.value = ev.ok && ev.accountSourceId === activeSourceId.value
          ? ev.sourceAccount || {} : { failed: !ev.ok }
      }
      if (quotaDeferred && !document.hidden && state.view === 'discover') refreshQuota()
      if (quotaReq && String(ev.reqId) === quotaReq) {
        quotaReq = ''
        if (!ev.ok) toast(ev.authFailed ? '登录已失效，请重新授权' : '未能刷新额度，请稍后重试', 'error')
        return
      }
      state.loading = false
      state.loadingMore = false
      if (!ev.ok) {
        if (ev.authFailed) {
          const sid = ev.authSourceId || activeSourceId.value
          const src = customSources.value.find((s) => s && s.id === sid)
          if (src?.account?.device) {
            toast('此源需要登录，请点击源名称旁的登录按钮', 'error')
            state.hasMore = false
            state.items = []
            return
          }
          if (src) {
            authPromptSource.value = src
            authPromptReason.value = ev.error || '鉴权失效（HTTP 401/403），请重新从官网复制并粘贴有效凭证'
          }
          toast(ev.error || '鉴权失效，请重新配置壁纸源凭证', 'error')
          state.hasMore = false
          if (!state.appendMode) state.items = []
          return
        }
        if (state.appendMode) {
          state.loadMoreError = ev.error || '加载下一页失败'
          state.hasMore = true
        } else {
          state.pageError = ev.error || '壁纸源暂时无法连接'
          state.hasMore = false
          state.items = []
        }
        return
      }
      state.loadMoreError = ''
      const incoming = ev.items || []
      if (state.appendMode) {
        const seen = new Set(state.items.map((it) => it.id))
        const merged = state.items.slice()
        for (const it of incoming) {
          if (!it || seen.has(it.id)) continue
          seen.add(it.id)
          merged.push(it)
        }
        state.items = merged
        autoFillAllowed = false
        if (pendingUserScroll) {
          autoFillAllowed = true
          pendingUserScroll = false
        }
      } else {
        state.items = incoming
      }
      state.pages = Math.max(1, ev.pages || 1)
      state.total = ev.total || 0
      state.hasMore = !!ev.hasMore
      state.scanLimited = !!ev.scanLimited
      state.scannedPages = Number(ev.scannedPages || 0)
      state.page = ev.page || pendingPage
      if (!state.appendMode && pendingRestoreScroll > 0) {
        const targetY = pendingRestoreScroll
        pendingRestoreScroll = 0
        nextTick(() => requestAnimationFrame(() => {
          const sc = scrollEl.value || document.querySelector('.scroll')
          if (sc) sc.scrollTop = targetY
        }))
      }
      break
    }
    case 'topology':
      if (Array.isArray(ev.monitors)) state.monitors = ev.monitors
      break
    case 'engine': {
      state.engine = Object.assign({}, state.engine, ev.state || {})
      const slots = state.engine.slots || []
      const sceneSlot = slots.find((s) => s.mode === 'scene' && s.sceneId)
      if (sceneSlot) {
        const sc = scenesList.value.find((x) => x.id === sceneSlot.sceneId)
        currentItem.value = {
          id: 'scene:' + sceneSlot.sceneId,
          kind: 'scene',
          provider: 'scene',
          sceneId: sceneSlot.sceneId,
          title: (sc && sc.name) || (currentItem.value && currentItem.value.sceneId === sceneSlot.sceneId ? currentItem.value.title : sceneSlot.sceneId),
          typeName: '互动壁纸',
          thumb: (sc && sc.thumbUrl) || (currentItem.value && currentItem.value.thumb) || '',
          preview: (sc && sc.thumbUrl) || (currentItem.value && currentItem.value.preview) || '',
          isVideo: false
        }
        break
      }
      const slot = slots.find((s) => s.hasMedia && s.path)
      if (slot) {
        if (!currentItem.value || normalize(currentItem.value.localPath || '') !== normalize(slot.path)) {
          const found = foundItemByPath(slot.path)
          if (found) currentItem.value = found
          else if (!currentItem.value) currentItem.value = { id: 'path:' + slot.path, title: slot.path.split(/[\\/]/).pop(), isVideo: !!slot.isVideo, localPath: slot.path, provider: 'local' }
        }
      } else if (state.engine.ready && !applyState.active) {
        currentItem.value = null
      }
      break
    }
    case 'mixer': {
      state.settings.muted = !!ev.muted
      state.settings.volume = Number(ev.volume)
      state.engine.muted = !!ev.effective
      state.engine.volume = state.settings.volume
      break
    }
    case 'desktop_icons': {
      desktopIcons.value = typeof ev.visible === 'boolean' ? ev.visible : null
      break
    }
    case 'settings': {
      state.settings = Object.assign({}, state.settings, ev.settings || {})
      applyTheme()
      break
    }
    case 'perf_tick': {
      perf.workingSetMb = Number(ev.workingSetMb || 0)
      perf.privateMb = Number(ev.privateMb || 0)
      perf.mode = ev.mode || 'idle'
      perf.paused = !!ev.paused
      perf.sceneFps = Number(ev.sceneFps || 30)
      break
    }
    case 'library': {
      state.library = ev.library || []
      if (ev.removedPaths?.length) {
        const removed = new Set(ev.removedPaths.map(p => p.toLowerCase()))
        for (const it of [...state.items, ...state.favorites]) {
          if (!removed.has(it.localPath?.toLowerCase())) continue
          if (it.provider === 'local') it.missing = true
          else { it.localPath = ''; it.thumbLocal = '' }
        }
      }
      break
    }
    case 'favs': {
      state.favorites = ev.favorites || []
      state.settings.favorites = state.favorites
      break
    }
    case 'progress': {
      if (ev.purpose === 'apply' && matchesApply(ev)) {
        applyState.stage = '正在下载壁纸文件…'
        applyState.percent = ev.total ? Math.min(99, Math.round((ev.done / ev.total) * 100)) : applyState.percent
        if (ev.title) applyState.title = ev.title
      }
      break
    }
    case 'apply_done': {
      if (ev.ok && ev.item?.provider) refreshQuota(ev.item.provider)
      if (ev.ok && ev.item && ev.item.kind === 'scene') {
        currentItem.value = ev.item
        if (ev.monitor == null || ev.monitor < 0 || applyState.monitor < 0 || applyState.monitor === ev.monitor)
          applyState.active = false
        break
      }
      // 即使不是从当前面板发起（例如托盘下一张或播放列表后台轮换），也要同步 currentItem
      if (ev.ok && ev.item) currentItem.value = ev.item
      if (!matchesApply(ev)) {
        if (!ev.reqId && (ev.monitor < 0 || ev.monitor === applyState.monitor || applyState.monitor < 0))
          applyState.active = false
        return
      }
      if (ev.ok) {
        applyState.percent = 100
        applyState.stage = '已应用到桌面'
        if (pendingDetailSync && String(pendingDetailSync.id) === String(ev.id)) {
          const snap = pendingDetailSync.draft
          pendingDetailSync = null
          state.settings.fit = snap.fit
          state.settings.speed = Number(snap.speed || 1)
          state.settings.brightness = Number(snap.brightness || 0)
          state.settings.contrast = Number(snap.contrast || 0)
          state.settings.saturation = Number(snap.saturation || 0)
          state.settings.hue = Number(snap.hue || 0)
          activeEyePreset.value = snap.eyePreset
          ctl('fit', snap.fit); ctl('speed', Number(snap.speed || 1))
          ctl('brightness', Number(snap.brightness || 0)); ctl('contrast', Number(snap.contrast || 0))
          ctl('saturation', Number(snap.saturation || 0)); ctl('hue', Number(snap.hue || 0))
          saveNow()
          if (detailItem.value && String(detailItem.value.id) === String(ev.id)) detailSyncDesktop.value = true
        }
        dismissAppliedAfter(950)
      } else {
        if (pendingDetailSync && String(pendingDetailSync.id) === String(ev.id)) pendingDetailSync = null
        applyState.error = ev.error || '应用失败'
        applyState.stage = ev.error || '应用失败'
        toast(ev.error || '应用壁纸失败', 'error')
        dismissAppliedAfter(1200)
      }
      break
    }
    case 'download_done': {
      if (ev.ok && ev.item?.provider) refreshQuota(ev.item.provider)
      if (ev.ok) {
        toast('已下载到本地库', 'ok')
      } else toast(ev.error || '下载失败', 'error')
      break
    }
    case 'toast': toast(ev.msg, ev.level || 'info'); break
    case 'processes': rulesProcesses.value = ev.items || []; break
    case 'diagnostics':
      diag.value = Object.assign({}, ev.data || {}, {
        priority: ev.priority, priorityActual: ev.priorityActual, webviewSleep: ev.webviewSleep,
        webviewSleepDelay: ev.webviewSleepDelay ?? 10, memory: ev.memory || null,
        suspendStatus: ev.suspendStatus || ev.memory?.suspendStatus || '',
        sceneDeepSleep: ev.sceneDeepSleep ?? ev.memory?.sceneDeepSleep ?? true,
        sceneDeepSleepDelay: ev.sceneDeepSleepDelay ?? ev.memory?.sceneDeepSleepDelay ?? 30,
        pauseReason: ev.pauseReason || '',
        pauseReasonCode: ev.pauseReasonCode || 'none',
        pauseExe: ev.pauseExe || '',
        pauseMonitor: ev.pauseMonitor ?? -1,
        autostart: ev.autostart, autostartDelay: ev.autostartDelay
      })
      if (modal.diagnostics) modal.diagnostics = true
      break
    case 'open_settings': setView('settings'); break
    case 'spotlight': openSpot(); break
    case 'folder': state.settings.downloadDir = ev.path; state.downloadDir = ev.path; toast('下载目录已更新', 'ok'); break
    case 'cache_preview':
    case 'cache': storagePrompt.value = ev; break
    case 'window_state': state.windowMaximized = !!ev.maximized; break
    case 'mascots': {
      const files = ev.customMascots || {}
      for (const [key, target] of pendingMascotImports) {
        if (!files[key] || files[key] === customMascots.value[key]) continue
        pendingMascotImports.delete(key)
        setSkinOverride('mascotSource', 'picked', target)
      }
      customMascots.value = files
      break
    }
    case 'themes':
      customThemes.value = Array.isArray(ev.customThemes) ? ev.customThemes : []
      applyTheme()
      break
    case 'theme_saved':
      if (ev.id) {
        updateSetting('skin', 'custom:' + ev.id)
        workshopTab.value = 'custom'
        themeBuilder.open = false
      }
      break
    case 'sources': {
      const before = activeCustomSourceObj.value
      customSources.value = Array.isArray(ev.customSources) ? ev.customSources : []
      const after = activeCustomSourceObj.value
      if (ev.removedIds?.includes(state.settings.activeSource)) {
        const fallback = 'builtin:original'
        const options = enabledSourceOptions.value.filter(o => o.value !== temporaryCatalog.value?.id)
        const next = ev.nextSource || options.find(o => o.value === fallback)?.value || options[0]?.value || fallback
        if (temporaryCatalog.value) {
          state.settings.activeSource = next
          scheduleSave()
        } else switchActiveSource(next)
        break
      }
      if (before && (before.hasAuthSaved && !after?.hasAuthSaved || before.endpoint !== after?.endpoint ||
          JSON.stringify(before.account) !== JSON.stringify(after?.account))) {
        clearSourceAccess()
        if (state.view === 'discover') loadPage(1)
      }
      if (!enabledSourceOptions.value.some((o) => o.value === state.settings.activeSource)) {
        state.settings.activeSource = enabledSourceOptions.value[0]?.value || 'builtin:original'
        scheduleSave()
      }
      break
    }
    case 'source_test':
      if (ev.id) {
        sourceTestingIds[ev.id] = false
        sourceTestResultsById[ev.id] = {
          id: ev.id,
          ok: !!ev.ok,
          authFailed: !!ev.authFailed,
          count: Number(ev.count || 0),
          elapsedMs: Number(ev.elapsedMs || 0),
          samples: ev.samples || [],
          error: ev.error || ''
        }
      }
      sourceTestResult.value = { id: ev.id, ok: !!ev.ok, count: Number(ev.count || 0), elapsedMs: Number(ev.elapsedMs || 0), samples: ev.samples || [], error: ev.error || '' }
      toast(ev.ok ? `壁纸源测试成功：返回 ${Number(ev.count || 0)} 条（${Number(ev.elapsedMs || 0)} ms）` : `壁纸源测试失败：${ev.error || '连接失败'}`, ev.ok ? 'ok' : 'error')
      if (ev.authFailed && ev.id) {
        const src = customSources.value.find((s) => s && s.id === ev.id)
        if (src && !src.account?.device) {
          authPromptSource.value = src
          authPromptReason.value = ev.error || 'HTTP 401/403 鉴权失败，请重新粘贴凭证'
        }
      }
      break
    case 'manifest_preview': {
      if (!modal.sources || !ev.id) {
        send({ cmd:'manifest_close' })
        break
      }
      closeModal('sources')
      temporaryCatalog.value = ev.catalog || {
        id: ev.id, name: ev.name, type: 'json_feed', listPath: 'wallpapers',
        pagination: { mode:'local' }, search: { placeholder:'搜索当前清单的标题和标签…' }
      }
      switchActiveSource(ev.id)
      break
    }
    case 'source_saved':
      sourceSavedSeq.value += 1
      if (ev.needsAuth && ev.id) {
        const src = customSources.value.find((s) => s && s.id === ev.id)
        if (src && !src.account?.device) {
          authPromptSource.value = src
          authPromptReason.value = ''
        }
      }
      break
    case 'source_creds_saved':
      if (state.view === 'discover' && ev.id && activeSourceId.value === ev.id) {
        loadPage(1)
      }
      break
    case 'source_folder':
      pickedSourceFolder.value = ev.path || ''
      break
    case 'theme_mascot_picked':
      pickedThemeMascot.value = ev.image || ''
      break
    case 'scenes':
      scenesList.value = Array.isArray(ev.scenes) ? ev.scenes : []
      if (currentItem.value && currentItem.value.kind === 'scene' && currentItem.value.sceneId) {
        const hit = scenesList.value.find((x) => x.id === currentItem.value.sceneId)
        if (hit) {
          currentItem.value = Object.assign({}, currentItem.value, {
            title: hit.name || currentItem.value.title,
            thumb: hit.thumbUrl || currentItem.value.thumb,
            preview: hit.thumbUrl || currentItem.value.preview
          })
        }
      }
      break
    case 'scene_replaced':
    case 'edit_imported_scene':
      importedForEdit.value = { id: ev.sceneId, refreshOnly: ev.type === 'scene_replaced' }
      break
    case 'hardware_access':
      if (Number.isSafeInteger(ev.sequence)) {
        if (ev.sequence <= lastHardwareSequence) break
        lastHardwareSequence = ev.sequence
      } else if (lastHardwareSequence >= 0) break
      hardwareAccessState.value = { preview: ev.preview || null, desktop: Array.isArray(ev.desktop) ? ev.desktop : [], samplerActive: ev.samplerActive === true, reason: ev.reason || '', request: ev.request || null }
      break
    case 'audio_access':
      if (!Number.isSafeInteger(ev.sequence) || ev.sequence < 0 || ev.sequence <= lastAudioSequence) break
      lastAudioSequence = ev.sequence
      audioAccessState.value = { sequence: ev.sequence, preview: ev.preview || null, desktop: Array.isArray(ev.desktop) ? ev.desktop : [], samplerActive: ev.samplerActive === true, reason: ev.reason || '', request: ev.request || null }
      break
    case 'scene_code':
      sceneCodeData.value = { error: ev.error, sceneId: ev.sceneId, reqId: ev.reqId || '', html: ev.html || '', manifest: ev.manifest || '' }
      break
    case 'scene_saved': {
      const ok = ev.ok !== false
      const pending = pendingSceneSaves.get(ev.reqId)
      if (pending) {
        pendingSceneSaves.delete(ev.reqId)
        pending.onResult?.(ev)
        if (ok && pending.applyAfter && ev.sceneId) {
          applyScene({ sceneId: ev.sceneId, props: pending.props || {}, monitor: -1 })
        }
      }
      break
    }
    case 'scene_import_conflict':
      if (ev.token && !importQueue.value.some(c => c.token === ev.token)) {
        importQueue.value.push({ token: ev.token, sceneId: ev.sceneId, name: ev.name || ev.sceneId, suggestedId: ev.suggestedId })
        if (state.view !== 'creator') setView('creator')
      }
      break
    case 'window_hidden': {
      hardwareHostVisible.value = false
      // Flush any pending debounced settings immediately before hide/minimize/sleep (Item 05)
      if (saveTimer) saveNow()
      // WebView2 closes its sessionStorage on deep sleep. Keep drafts in this process only.
      const creatorDrafts = {}
      let keepEditor = !!importQueue.value.length || pendingSceneSaves.size > 0
      try {
        if (creatorRef.value?.flushDraft() === false) keepEditor = true
        for (const key of Object.keys(sessionStorage)) {
          if (key.startsWith('ccwall_code_draft_v1:')) creatorDrafts[key] = sessionStorage.getItem(key)
        }
      } catch { keepEditor = true }
      const scEl = scrollEl.value || document.querySelector('.scroll')
      send({
        cmd: 'save_ui_session',
        session: {
          creatorDrafts, keepEditor,
          view: state.view,
          activeSource: temporaryCatalog.value ? state.settings.activeSource : activeSourceId.value,
          q: temporaryCatalog.value ? '' : state.q || '',
          filter: temporaryCatalog.value ? 'all' : state.filter || 'all',
          catId: temporaryCatalog.value ? '' : activeCustomCatId.value || '',
          page: temporaryCatalog.value ? 1 : state.page || 1,
          scrollTop: !temporaryCatalog.value && scEl ? Math.round(scEl.scrollTop) : 0,
          previousItem: previousItem.value || null
        }
      })
      releaseAllDomVideos()
      break
    }
    case 'window_visible':
      hardwareHostVisible.value = true
      autoFillAllowed = true
      nextTick(() => {
        if (isInfinite.value) setupSentinel()
        setupAutoplay()
      })
      break
    case 'scene_media_picked':
      pickedSceneMedia.value = { path: ev.path || '', url: ev.url || '', isVideo: !!ev.isVideo }
      break
    case 'portal_skipped':
      portal.syncing = false
      break
    case 'portal_error':
      clearPortal(ev.message || '官网内容同步失败')
      break
    case 'official_content':
      if (releaseChannel.value && ev.portal?.schema === 1) {
        // Older servers may still send a personal recipient name. Never render that field.
        const data = { ...ev.portal }
        if (data.support) {
          const { enabled, wechatPay, alipay, payee, message } = data.support
          const thanks = typeof message === 'string' ? message : ''
          data.support = { enabled, wechatPay, alipay, message: payee ? thanks.replaceAll(String(payee), '爬爬壁纸') : thanks }
        }
        Object.assign(portal, {data, syncing:false, error:'', syncedAt: new Date().toLocaleTimeString('zh-CN',{hour12:false})})
        const published = Array.isArray(ev.notes) ? ev.notes.filter(s => typeof s === 'string' && s.trim()) : []
        if (published.length) {
          state.buildInfo.title = ev.title || (state.appName + ' v' + state.version + ' 更新内容')
          state.buildInfo.summary = ''
          state.buildInfo.notes = published
        }
      }
      break
    case 'update_available':
      updateState.checkFailed = false
      modal.whatsNew = false
      resetTransfer()
      updateState.syncedAt = new Date().toLocaleString('zh-CN',{hour12:false})
      updateState.checking = false
      updateState.downloading = false
      updateState.percent = 0
      updateState.error = ''
      updateState.latestVersion = ev.version || ''
      updateState.releaseDate = ev.releaseDate || ''
      updateState.title = ev.title || `爬爬壁纸 v${ev.version || ''}`
      updateState.notes = Array.isArray(ev.notes) ? ev.notes : []
      updateState.downloadUrl = ev.downloadUrl || ''
      updateState.fileSize = ev.fileSize || ''
      updateState.sha256 = ev.sha256 || ''
      updateState.statusText = `发现新版本 v${updateState.latestVersion}`
      modal.update = true
      break
    case 'update_status':
      updateState.checkFailed = ev.status === 'error'
      if (ev.status === 'error' && !portal.error && (portal.syncing || !portal.data))
        clearPortal(ev.message || '官网内容同步失败')
      if (ev.ok) updateState.syncedAt = new Date().toLocaleString('zh-CN',{hour12:false})
      updateState.checking = ev.status === 'checking'
      if (ev.message) updateState.statusText = ev.message
      if (['latest','unpublished'].includes(ev.status) && ev.manual) toast(ev.message || `当前已是最新版 v${state.version}`, 'ok')
      else if (ev.status === 'error' && ev.manual) toast(ev.message || '检查更新失败，请稍后重试', 'error')
      break
    case 'update_progress':
      if (!updateState.downloading || updateState.cancelled) break
      updateState.bytesPerSecond = Number(ev.bytesPerSecond || 0)
      updateState.received = Number(ev.done || 0)
      updateState.lanes = Number(ev.lanes || 1)
      updateState.verifying = ev.total > 0 && ev.done === ev.total
      updateState.percent = ev.total ? Math.min(99, Math.round((ev.done / ev.total) * 100)) : 0
      break
    case 'update_cancelled':
      // The UI already returned to the offer. Never revive a cancelled attempt.
      break
    case 'update_verified':
      if (!updateState.downloading || updateState.cancelled) break
      updateState.downloading = updateState.verifying = false
      updateState.verified = true
      updateState.percent = 100
      break
    case 'update_ready':
      resetTransfer()
      modal.update = false
      toast('正在启动安装程序…', 'ok')
      break
    case 'update_error':
      if (updateState.cancelled) break
      resetTransfer()
      updateState.checking = false
      updateState.error = ev.error || '下载更新失败'
      toast(updateState.error, 'error')
      break
  }
}

function toast(msg, level = 'info') {
  if (!msg) return
  const id = ++toastSeq
  toasts.value.push({ id, msg, level })
  setTimeout(() => { toasts.value = toasts.value.filter((t) => t.id !== id) }, 3200)
}

/* ───────────────────────── data actions ───────────────────────── */
function loadPage(p, append = false, silent = false) {
  const page = Math.max(1, p)
  const provider = activeSourceId.value || 'builtin:original'
  if (blockedByLogin.value) {
    ++state.reqId
    state.items = []
    state.total = 0
    state.loading = state.loadingMore = state.hasMore = false
    return
  }
  if (!append) {
    autoFillAllowed = true
    lastAutoLoadAt = performance.now()
    pendingUserScroll = false
    state.scanLimited = false
    state.scannedPages = 0
    clearTimeout(autoRetryTimer)
    autoRetryTimer = 0
    if (scrollEl.value) scrollEl.value.scrollTop = 0
    heroScroll.value = 0
    backTopShown.value = false
    vLastScrollTop = 0
    updateVirtualWindow(0)
  }
  pendingPage = page
  state.pageError = ''
  state.loadMoreError = ''
  state.appendMode = append
  if (append) {
    state.loadingMore = true
  } else if (!silent) {
    state.loading = true
    state.loadingMore = false
  }
  state.reqId += 1
  const catObj = activeCustomCategories.value.find((c) => c.id === activeCustomCatId.value) || activeCustomCategories.value[0] || null
  const catParams = (catObj && catObj.params && typeof catObj.params === 'object') ? catObj.params : {}
  const filterValues = {}
  for (const f of activeCustomFiltersSchema.value) {
    if (!f || !f.key) continue
    const val = activeCustomFilters[f.key]
    if (f.type === 'toggle') {
      if (val) filterValues[f.key] = '1'
    } else if (val !== undefined && val !== '') {
      filterValues[f.key] = String(val)
    }
  }
  quotaReq = ''
  pagePending = !isMock.value
  lastGalleryQuery = { cmd:'page', provider, kind:state.kind, page, filter:state.filter, q:state.q, catParams, filterValues }
  send({ ...lastGalleryQuery, reqId:String(state.reqId) })
  if (separateStatus.value && !statusReq && (!lastSync || (page === 1 && !append))) refreshQuota(provider, 0)
  if (isMock.value) {
    state.loading = false
    state.loadingMore = false
    const tag = provider === 'wallhaven' ? 'Wallhaven' : activeSourceLabel.value
    const makeBatch = (pg) => JSON.parse(JSON.stringify(MOCK_ITEMS)).map((it, idx) => ({
      ...it,
      id: `${provider}_p${pg}_${idx}`,
      provider,
      typeName: `${tag}壁纸`,
      title: `${tag}精选 #${pg}-${idx + 1}`
    }))
    if (append) {
      state.items = [...state.items, ...makeBatch(page)]
      state.page = page
      state.pages = 3
      state.hasMore = page < 3
    } else {
      state.items = makeBatch(page)
      state.page = page
      state.pages = 3
      state.hasMore = page < 3
    }
  }
  if (append) nextTick(setupSentinel)
}
function loadMore() {
  if (!isInfinite.value || state.loading || state.loadingMore || state.loadMoreError || state.scanLimited || !state.hasMore) return
  if (state.page >= Math.max(1, state.pages)) { state.hasMore = false; return }
  autoFillAllowed = false
  lastAutoLoadAt = performance.now()
  loadPage(state.page + 1, true)
}
function continueSearchScan() {
  if (state.loadingMore) return
  state.scanLimited = false
  loadPage(state.page + 1, true)
}
function resetDynamicSourceControls(src) {
  for (const k of Object.keys(activeCustomFilters)) delete activeCustomFilters[k]
  if (src && Array.isArray(src.categories) && src.categories.length) {
    activeCustomCatId.value = src.categories[0].id
  } else {
    activeCustomCatId.value = ''
  }
  if (src && Array.isArray(src.filters)) {
    for (const f of src.filters) {
      if (!f || !f.key) continue
      if (f.default !== undefined) activeCustomFilters[f.key] = f.default
      else if (f.type === 'select' && Array.isArray(f.options) && f.options.length) {
        const first = f.options[0]
        activeCustomFilters[f.key] = typeof first === 'object' ? first.value : first
      } else if (f.type === 'toggle') {
        activeCustomFilters[f.key] = false
      }
    }
  }
}
function switchActiveSource(id) {
  const nextId = id || 'builtin:original'
  const transient = temporaryCatalog.value?.id === nextId
  if (!transient && temporaryCatalog.value) {
    temporaryCatalog.value = null
    send({ cmd:'manifest_close' })
  }
  if (!transient) state.settings.activeSource = nextId
  state.q = ''
  state.filter = 'all'
  state.total = 0
  state.pages = 1
  state.page = 1
  heroIndex.value = 0
  studioPick.value = (studioPick.value + 1 + Math.floor(Math.random() * 3)) % 4
  heroScroll.value = 0
  state.items = []
  const cs = customSources.value.find((s) => s && s.id === nextId) || null
  resetDynamicSourceControls(cs)
  if (transient) {
    if (state.view !== 'discover') {
      discoverSavedQuery = ''
      discoverSavedFilter = 'all'
      discoverScrollTop = 0
      setView('discover')
    } else loadPage(1)
    return
  }
  scheduleSave()
  if (manualAuth(cs) && !cs.hasAuthSaved) {
    authPromptSource.value = cs
    authPromptReason.value = ''
    return
  }
  if (state.view === 'discover') loadPage(1)
}
function selectCustomCategory(catId) {
  activeCustomCatId.value = catId
  if (state.view === 'discover') loadPage(1)
}
function updateCustomFilter(key, val) {
  activeCustomFilters[key] = val
  if (state.view === 'discover') loadPage(1)
}
function saveSourceCreds(payload) {
  if (!payload || !payload.id) return
  send({ cmd: 'source_creds_save', id: payload.id, fields: payload.fields || {} })
}
function clearSourceCreds(payload) {
  if (!payload || !payload.id) return
  send({ cmd: 'source_creds_clear', id: payload.id })
}
const searchHistory = ref((() => {
  try { return JSON.parse(localStorage.getItem('ccwall.searchHistory') || '[]').slice(0, 8) } catch { return [] }
})())
function recordSearchHistory(term) {
  const t = String(term || '').trim()
  if (!t || temporaryCatalog.value) return
  const next = [t, ...searchHistory.value.filter((x) => x !== t)].slice(0, 8)
  searchHistory.value = next
  try { localStorage.setItem('ccwall.searchHistory', JSON.stringify(next)) } catch {}
}
function clearSearchHistory() {
  searchHistory.value = []
  try { localStorage.removeItem('ccwall.searchHistory') } catch {}
}
function pickHotTag(tag) {
  state.q = tag
  recordSearchHistory(tag)
  searchFocused.value = false
  if (state.view !== 'discover') state.view = 'discover'
  loadPage(1)
}
function searchFromDetailTag(tag) {
  if (!tag) return
  closeDetail()
  pickHotTag(tag)
}
function randomSurpriseWallpaper() {
  const pool = listItems.value.length ? listItems.value : [...state.library, ...state.favorites, ...state.items]
  const usable = pool.filter((x) => x && x.id && (!currentItem.value || x.id !== currentItem.value.id))
  if (!usable.length) {
    send({ cmd: 'random' })
    return
  }
  const pick = usable[Math.floor(Math.random() * usable.length)]
  apply(pick)
  toast(`手气不错：已为你换上「${displayTitle(pick)}」`, 'ok')
}
function onSearchBlur() {
  setTimeout(() => { searchFocused.value = false }, 160)
}
function retryLoadMore() {
  if (!isInfinite.value || state.loadingMore) return
  state.loadMoreError = ''
  loadPage(state.page + 1, true)
}
function sentinelNearView() {
  const s = sentinelEl.value || null
  const sc = scrollEl.value || null
  if (!s || !sc) return false
  const r = s.getBoundingClientRect()
  const sr = sc.getBoundingClientRect()
  return r.top <= sr.bottom + 420 && r.bottom >= sr.top - 420
}
function tryAutoFill() {
  if (!isInfinite.value || state.loading || state.loadingMore || state.scanLimited || !state.hasMore || !autoFillAllowed) return
  const wait = 280 - (performance.now() - lastAutoLoadAt)
  if (wait > 0) {
    clearTimeout(autoRetryTimer)
    autoRetryTimer = setTimeout(tryAutoFill, wait + 8)
    return
  }
  nextTick(() => {
    if (!isInfinite.value || state.loading || state.loadingMore || !state.hasMore || !autoFillAllowed) return
    if (performance.now() - lastAutoLoadAt < 280) return
    if (!sentinelNearView()) return
    loadMore()
  })
}
function setupSentinel() {
  if (sentinelIo) { sentinelIo.disconnect(); sentinelIo = null }
  if (!isInfinite.value || state.loading || !sentinelEl.value) return
  sentinelIo = new IntersectionObserver((entries) => {
    if (entries.some((en) => en.isIntersecting)) tryAutoFill()
  }, { root: scrollEl.value || null, rootMargin: '0px 0px 420px 0px', threshold: 0 })
  sentinelIo.observe(sentinelEl.value)
}
function backToTop() {
  if (scrollEl.value) scrollEl.value.scrollTo({ top: 0, behavior: 'smooth' })
}
function onPageInput(e) {
  const max = Math.max(1, Number(state.pages) || 1)
  const n = Math.max(1, Math.min(max, parseInt(e.target.value, 10) || state.page))
  e.target.value = n
  if (n !== state.page) loadPage(n)
}
let discoverScrollTop = 0
let discoverSavedQuery = ''
let discoverSavedFilter = 'all'
function setView(v) {
  if (v === 'settings') {
    modal.whatsNew = false
    openModal('settings')
    return
  }
  if (v === state.view) return
  if (state.view === 'discover') {
    discoverScrollTop = scrollEl.value ? scrollEl.value.scrollTop : 0
    discoverSavedQuery = state.q || ''
    discoverSavedFilter = state.filter || 'all'
  }
  if (v === 'creator' && state.view !== 'creator') {
    sidebarBeforeCreator.value = sidebarCollapsed.value
    sidebarCollapsed.value = true
  } else if (state.view === 'creator' && v !== 'creator') {
    sidebarCollapsed.value = sidebarBeforeCreator.value
  }
  state.view = v
  // 本地库/收藏默认展示全部；不要把探索画廊选中的“视频/静态”筛选带过去，
  // 否则库里明明有条目，页面却显示“本地库还是空的”。
  state.filter = v === 'discover' ? (discoverSavedFilter || 'all') : 'all'
  autoPlayIds.value = []
  if (v === 'discover') {
    state.q = discoverSavedQuery
    if (!state.items.length) {
      loadPage(1)
    } else {
      nextTick(() => {
        const sc = scrollEl.value || document.querySelector('.scroll')
        if (sc) sc.scrollTop = discoverScrollTop
        heroScroll.value = discoverScrollTop
        measureVirtualGrid()
        if (isInfinite.value) setupSentinel()
      })
    }
  } else {
    state.q = ''
    nextTick(() => {
      const sc = scrollEl.value || document.querySelector('.scroll')
      if (sc) sc.scrollTop = 0
      heroScroll.value = 0
    })
  }
}
function exitCreator() {
  setView('discover')
}
function heroStep(dir) {
  const n = heroPool.value.length
  if (n < 2) return
  heroIndex.value = (heroIndex.value + dir + n) % n
}
function toggleHero() {
  heroCollapsed.value = !heroCollapsed.value
  try { localStorage.setItem('ccwall.heroCollapsed', heroCollapsed.value ? '1' : '0') } catch (err) {}
  autoFillAllowed = true
  pendingUserScroll = false
  lastAutoLoadAt = performance.now()
  if (state.view === 'discover') {
    if (!heroCollapsed.value) {
      // 从收起精选瀑布流切回展开精选分页模式：重置滚动并同步回到第 1 页
      if (scrollEl.value) scrollEl.value.scrollTop = 0
      heroScroll.value = 0
      state.hasMore = true
      state.loadingMore = false
      loadPage(1)
    } else if (!state.items.length) {
      state.hasMore = true
      state.loadingMore = false
      loadPage(1)
    } else {
      nextTick(() => {
        setupSentinel()
        tryAutoFill()
      })
    }
  }
}
let previewResumeTimer=0
const scrollingGrid=ref(false)
function onScroll(e) {
  if (!scrollingGrid.value) {
    scrollingGrid.value=true
    clearTimeout(ambientTimer)
    hoverItem.value=null
  }
  clearTimeout(previewResumeTimer)
  previewResumeTimer=setTimeout(()=>scrollingGrid.value=false,170)
  const el = e.currentTarget
  const top = el.scrollTop
  const trusted = e.isTrusted
  const restoring=Math.abs(top-restoredTop)<1
  if(!restoring)rememberRow(top)
  vLastScrollTop = top
  if (!scrollRaf) {
    scrollRaf = requestAnimationFrame(() => {
      scrollRaf = 0
      const curTop = scrollEl.value ? scrollEl.value.scrollTop : vLastScrollTop
      if (!heroCollapsed.value) heroScroll.value = curTop
      const showBtn = curTop > 480
      if (backTopShown.value !== showBtn) backTopShown.value = showBtn
      updateVirtualWindow(curTop)
    })
  }
  if (isInfinite.value && trusted && !restoring) onUserScroll()
}
function onUserScroll() {
  if (!isInfinite.value) return
  pendingUserScroll = true
  if (state.loading || state.loadingMore) return
  autoFillAllowed = true
  pendingUserScroll = false
  nextTick(tryAutoFill)
}
let ambientTimer=0
function onCardHover(it) {
  if (scrollingGrid.value) return
  clearTimeout(ambientTimer)
  ambientTimer=setTimeout(()=>{hoverItem.value=it||null},180)
}
function onCardLeave() {
  clearTimeout(ambientTimer)
  if (hoverItem.value) ambientTimer=setTimeout(()=>{hoverItem.value=null},200)
}
function spawnRipple(e) {
  const fxStyle = activeClickFx.value
  if (fxStyle === 'none' || activeFxIntensity.value <= 0) return
  const target = e.target && e.target.closest
    ? e.target.closest('.hover-apply, .fav-btn, .btn.primary, .hero-actions .btn, .detail-actions .btn')
    : null
  if (!target) return
  const r = target.getBoundingClientRect()
  const size = Math.max(56, Math.max(r.width, r.height) * 2.1)
  const s = document.createElement('span')
  s.className = 'ripple' + (fxStyle !== 'ripple' ? ' ripple-' + fxStyle : '')
  s.style.width = s.style.height = size + 'px'
  s.style.left = (e.clientX - size / 2) + 'px'
  s.style.top = (e.clientY - size / 2) + 'px'
  document.body.appendChild(s)
  setTimeout(() => s.remove(), 720)
}
function onDocClick(e) { spawnRipple(e) }
function clearSearch() {
  state.q = ''
  if (state.view === 'discover') loadPage(1)
  nextTick(focusGallerySearch)
}
function toggleSidebar() {
  sidebarCollapsed.value = !sidebarCollapsed.value
  try { localStorage.setItem('ccwall.sidebar', sidebarCollapsed.value ? '1' : '0') } catch (err) {}
  nextTick(() => {
    setupAutoplay()
  })
}
const windowControl='button,input,a,label,select,textarea,[role=button],[role=slider],[role=menu],.search,.win-btns,[contenteditable]'
let cancelTitleDrag
function startTitleDrag(e) {
  if(e.button!==0||e.target.closest(windowControl))return
  cancelTitleDrag?.()
  const x=e.screenX,y=e.screenY
  // A click must finish inside the WebView for the second click to maximize.
  function move(p){
    if(!(p.buttons&1))return cancel()
    if(Math.max(Math.abs(p.screenX-x),Math.abs(p.screenY-y))<3)return
    cancel()
    win('drag')
  }
  function cancel(){
    window.removeEventListener('mousemove',move)
    window.removeEventListener('mouseup',cancel)
    window.removeEventListener('blur',cancel)
    cancelTitleDrag=null
  }
  cancelTitleDrag=cancel
  window.addEventListener('mousemove',move)
  window.addEventListener('mouseup',cancel)
  window.addEventListener('blur',cancel)
}
onBeforeUnmount(()=>cancelTitleDrag?.())
function openModal(name) {
  if (name === 'playlist') initPlaylist()
  if (name === 'rules') initRules()
  if (name === 'diagnostics') { diag.value = null; send({ cmd: 'diagnostics' }) }
  if (name === 'topo') { topoSelected.value = activeMonitor.value ? activeMonitor.value.index : 0; topoPick.value = state.favorites[0] || nowPlaying.value || state.items[0] || null }
  modal[name] = true
}
function closeModal(name) {
  modal[name] = false
  if (name === 'detail') {
    detailZen.value = false
    detailItem.value = null
    detailOrigin.value = null
    if (detailVideo.value) {
      try { detailVideo.value.pause() } catch (err) {}
      detailVideo.value = null
    }
  }
}
function onSearchInput() {
  clearTimeout(searchTimer)
  searchTimer = setTimeout(() => {
    if (state.q && state.q.trim()) recordSearchHistory(state.q.trim())
    if (state.view === 'discover') loadPage(1)
  }, 320)
}
function onKey(e) {
  if (document.querySelector('dialog.papa-prompt[open]')) return
  if (e.key === 'Escape') {
    if (themeBuilder.open) { themeBuilder.open = false; return }
    if (modal.whatsNew) { dismissWhatsNew(); return }
    if (modal.update) { closeUpdate(); return }
    if (modal.spotlight) return closeModal('spotlight')
    if (modal.detail && detailZen.value) { detailZen.value = false; return }
    for (const k of ['detail', 'topo', 'playlist', 'rules', 'sources', 'appearance', 'diagnostics', 'settings']) if (modal[k]) { closeModal(k); return }
    if (selectingLibrary.value) resetSelection()
    return
  }
  if (state.view === 'library' && !Object.values(modal).some(Boolean) &&
      !e.target?.closest?.('input, textarea, select, [contenteditable]')) {
    if ((e.ctrlKey || e.metaKey) && e.key.toLowerCase() === 'a' && selectableRows.value.length) {
      e.preventDefault(); selectAllLibrary(); return
    }
    if (selectingLibrary.value && e.key === 'Delete' && selectedRows.value.length) {
      e.preventDefault(); askRemove(selectedRows.value); return
    }
  }
  if (modal.spotlight) {
    if (e.key === 'ArrowDown') { e.preventDefault(); spotIndex.value = Math.min(spotItems.value.length - 1, spotIndex.value + 1) }
    else if (e.key === 'ArrowUp') { e.preventDefault(); spotIndex.value = Math.max(0, spotIndex.value - 1) }
    else if (e.key === 'Enter') { e.preventDefault(); const it = spotItems.value[spotIndex.value]; if (it) { apply(it); closeModal('spotlight') } }
    return
  }
  if (modal.detail && detailItem.value && !(e.target && e.target.closest && e.target.closest('input, textarea, select'))) {
    if (e.key === 'ArrowLeft') { e.preventDefault(); detailStep(-1); return }
    if (e.key === 'ArrowRight') { e.preventDefault(); detailStep(1); return }
  }
  if (state.view === 'discover' && !isInfinite.value && !Object.values(modal).some(Boolean) && !(e.target && e.target.closest && e.target.closest('input, textarea, select'))) {
    if (e.key === 'PageUp') { e.preventDefault(); if (state.page > 1) loadPage(state.page - 1); return }
    if (e.key === 'PageDown') { e.preventDefault(); if (canNextPage.value) loadPage(state.page + 1); return }
  }
  if ((e.ctrlKey || e.metaKey) && e.key.toLowerCase() === 'k') { e.preventDefault(); focusGallerySearch() }
}

function openDetail(it, ev) {
  if (!it) return
  if (it.kind === 'scene') {
    creatorFocusSceneId.value = it.sceneId || ''
    setView('creator')
    return
  }
  const el = ev && ev.currentTarget && ev.currentTarget.getBoundingClientRect ? ev.currentTarget : null
  if (el) {
    const r = el.getBoundingClientRect()
    detailOrigin.value = { x: r.left + r.width / 2, y: r.top + r.height / 2 }
  } else detailOrigin.value = null
  const base = [...listItems.value]
  if (!base.some((x) => x.id === it.id)) base.unshift(it)
  detailList.value = base
  detailZen.value = false
  detailItem.value = it
  detailColors.value = []
  detailTab.value = 'adjust'
  detailMonitor.value = activeMonitor.value ? activeMonitor.value.index : -1
  initDetailDraft(it)
  modal.detail = true
  resetDetailVideo()
  const colorTarget = it.isVideo ? thumbSrc(it) : (previewSrc(it) || thumbSrc(it))
  if (colorTarget) analyzeColorUrl(colorTarget)
}
function rgbToHex(r, g, b) {
  return '#' + [r, g, b].map((v) => Math.max(0, Math.min(255, Math.round(v))).toString(16).padStart(2, '0')).join('').toUpperCase()
}
function describeRgbName(r, g, b) {
  const rn = r / 255, gn = g / 255, bn = b / 255
  const max = Math.max(rn, gn, bn), min = Math.min(rn, gn, bn), d = max - min
  const l = (max + min) / 2
  const s = d === 0 ? 0 : d / (1 - Math.abs(2 * l - 1))
  if (l < 0.16) return '夜墨黑'
  if (l > 0.88 && s < 0.18) return '雪原白'
  if (s < 0.14) return l > 0.55 ? '柔雾灰' : '石墨灰'
  let h = 0
  if (max === rn) h = ((gn - bn) / d + (gn < bn ? 6 : 0)) * 60
  else if (max === gn) h = ((bn - rn) / d + 2) * 60
  else h = ((rn - gn) / d + 4) * 60
  if (h < 18 || h >= 342) return l > 0.62 ? '玫瑰粉' : '绯红'
  if (h < 45) return l > 0.58 ? '暖金' : '日落橙'
  if (h < 72) return '明黄'
  if (h < 155) return l > 0.55 ? '薄荷绿' : '翠绿'
  if (h < 200) return '松石青'
  if (h < 252) return l < 0.42 ? '深空蓝' : '晴空蓝'
  if (h < 300) return '星云紫'
  return '樱桃粉'
}
function extractPaletteFromImage(img) {
  try {
    const c = document.createElement('canvas')
    c.width = 32; c.height = 32
    const ctx2 = c.getContext('2d', { willReadFrequently: true })
    if (!ctx2) return null
    ctx2.drawImage(img, 0, 0, 32, 32)
    const data = ctx2.getImageData(0, 0, 32, 32).data
    const buckets = new Map()
    let total = 0
    for (let i = 0; i < data.length; i += 4) {
      if (data[i + 3] < 128) continue
      const r = data[i], g = data[i + 1], b = data[i + 2]
      const qr = Math.round(r / 32) * 32
      const qg = Math.round(g / 32) * 32
      const qb = Math.round(b / 32) * 32
      const key = `${qr},${qg},${qb}`
      let entry = buckets.get(key)
      if (!entry) { entry = { count: 0, r: 0, g: 0, b: 0 }; buckets.set(key, entry) }
      entry.count++; entry.r += r; entry.g += g; entry.b += b; total++
    }
    if (!total) return null
    const sorted = [...buckets.values()].sort((a, b) => b.count - a.count)
    const picked = []
    for (const b of sorted) {
      const mr = b.r / b.count, mg = b.g / b.count, mb = b.b / b.count
      if (picked.some((p) => Math.hypot(p.r - mr, p.g - mg, p.b - mb) < 48)) continue
      picked.push({ r: mr, g: mg, b: mb, count: b.count })
      if (picked.length >= 4) break
    }
    const sum = picked.reduce((a, p) => a + p.count, 0) || 1
    return picked.map((p) => ({
      hex: rgbToHex(p.r, p.g, p.b),
      name: describeRgbName(p.r, p.g, p.b),
      pct: Math.max(8, Math.round((p.count / sum) * 100))
    }))
  } catch (err) {
    return null
  }
}
function onDetailImageLoad(ev) {
  const img = ev && ev.target
  if (!img || !img.naturalWidth) return
  const pal = extractPaletteFromImage(img)
  if (pal && pal.length) detailColors.value = pal
}
function analyzeColorUrl(url) {
  if (!url) return
  const img = new Image()
  img.crossOrigin = 'anonymous'
  img.onload = () => {
    const pal = extractPaletteFromImage(img)
    if (pal && pal.length) detailColors.value = pal
  }
  img.src = url
}
function copyHex(hex) {
  if (!hex) return
  if (navigator.clipboard && navigator.clipboard.writeText) {
    navigator.clipboard.writeText(hex).then(() => toast(`已复制色值 ${hex}`, 'ok')).catch(() => toast(`色值：${hex}`, 'info'))
  } else {
    toast(`色值：${hex}`, 'info')
  }
}
function matchEyePreset(b, c, s, h) {
  const hit = EYE_PRESETS.find((p) => p.brightness === Number(b || 0) && p.contrast === Number(c || 0) && p.saturation === Number(s || 0) && p.hue === Number(h || 0))
  return hit ? hit.key : ''
}
function initDetailDraft(it) {
  const active = isActiveItem(it)
  detailSyncDesktop.value = active
  if (active) {
    detailDraft.fit = state.settings.fit || 'cover'
    detailDraft.speed = Number(state.settings.speed || 1)
    detailDraft.brightness = Number(state.settings.brightness || 0)
    detailDraft.contrast = Number(state.settings.contrast || 0)
    detailDraft.saturation = Number(state.settings.saturation || 0)
    detailDraft.hue = Number(state.settings.hue || 0)
    detailDraft.eyePreset = matchEyePreset(detailDraft.brightness, detailDraft.contrast, detailDraft.saturation, detailDraft.hue)
  } else {
    detailDraft.fit = state.settings.fit || 'cover'
    detailDraft.speed = 1
    detailDraft.brightness = 0
    detailDraft.contrast = 0
    detailDraft.saturation = 0
    detailDraft.hue = 0
    detailDraft.eyePreset = 'orig'
  }
}
function syncDraftToDesktop() {
  state.settings.fit = detailDraft.fit
  state.settings.speed = Number(detailDraft.speed || 1)
  state.settings.brightness = Number(detailDraft.brightness || 0)
  state.settings.contrast = Number(detailDraft.contrast || 0)
  state.settings.saturation = Number(detailDraft.saturation || 0)
  state.settings.hue = Number(detailDraft.hue || 0)
  activeEyePreset.value = detailDraft.eyePreset
  ctl('fit', detailDraft.fit)
  ctl('speed', Number(detailDraft.speed || 1))
  ctl('brightness', Number(detailDraft.brightness || 0))
  ctl('contrast', Number(detailDraft.contrast || 0))
  ctl('saturation', Number(detailDraft.saturation || 0))
  ctl('hue', Number(detailDraft.hue || 0))
  saveNow()
}
function toggleDetailSync() {
  detailSyncDesktop.value = !detailSyncDesktop.value
  if (detailSyncDesktop.value) {
    syncDraftToDesktop()
    toast('已开启实时同步到桌面', 'ok')
  } else {
    toast('已切换为独立预览调参', 'info')
  }
}
function setDetailFit(v) {
  detailDraft.fit = v
  if (detailSyncDesktop.value) setFit(v)
}
function setDetailSpeed(v) {
  detailDraft.speed = Number(v)
  applyDetailPlayback()
  if (detailSyncDesktop.value) setSpeed(v)
}
function setDetailColor(key, v) {
  detailDraft.eyePreset = ''
  detailDraft[key] = Number(v)
  if (detailSyncDesktop.value) setColor(key, v)
}
function applyDetailEyePreset(preset) {
  if (!preset) return
  detailDraft.eyePreset = preset.key
  detailDraft.brightness = preset.brightness
  detailDraft.contrast = preset.contrast
  detailDraft.saturation = preset.saturation
  detailDraft.hue = preset.hue
  if (detailSyncDesktop.value) {
    activeEyePreset.value = preset.key
    state.settings.brightness = preset.brightness
    state.settings.contrast = preset.contrast
    state.settings.saturation = preset.saturation
    state.settings.hue = preset.hue
    ctl('brightness', preset.brightness)
    ctl('contrast', preset.contrast)
    ctl('saturation', preset.saturation)
    ctl('hue', preset.hue)
    saveNow()
    toast(`已应用「${preset.label}」色彩预设`, 'ok')
  } else {
    toast(`已预览「${preset.label}」色彩预设`, 'info')
  }
}
function applyFromDetail() {
  if (!detailItem.value) return
  const it = detailItem.value
  // 若新壁纸尚需联网下载，暂存参数在 apply_done 成功时再同步到桌面，避免下载期间提前改变旧壁纸色彩
  const alreadyLocal = !!(it.localPath || isActiveItem(it))
  if (alreadyLocal) {
    pendingDetailSync = null
    syncDraftToDesktop()
    detailSyncDesktop.value = true
  } else {
    pendingDetailSync = {
      id: it.id,
      draft: {
        fit: detailDraft.fit,
        speed: Number(detailDraft.speed || 1),
        brightness: Number(detailDraft.brightness || 0),
        contrast: Number(detailDraft.contrast || 0),
        saturation: Number(detailDraft.saturation || 0),
        hue: Number(detailDraft.hue || 0),
        eyePreset: detailDraft.eyePreset
      }
    }
  }
  apply(it, detailMonitor.value)
}
function onDetailVideoRef(el) {
  detailVideo.value = el
  applyDetailPlayback()
}
function resetDetailVideo() {
  videoState.playing = true; videoState.muted = true; videoState.time = 0; videoState.duration = 0
  nextTick(() => {
    applyDetailPlayback()
    if (detailVideo.value) {
      detailVideo.value.currentTime = 0
      detailVideo.value.play().catch(() => {})
    }
  })
}
function detailStep(dir) {
  if (!detailList.value.length) return
  if (dir < 0 && !detailHasPrev.value) return
  if (dir > 0 && !detailHasNext.value) return
  let idx = detailIndex.value
  if (idx < 0) idx = 0
  idx = (idx + dir + detailList.value.length) % detailList.value.length
  detailItem.value = detailList.value[idx]
  detailColors.value = []
  initDetailDraft(detailItem.value)
  resetDetailVideo()
  if (detailItem.value) {
    const ct = detailItem.value.isVideo ? thumbSrc(detailItem.value) : (previewSrc(detailItem.value) || thumbSrc(detailItem.value))
    if (ct) analyzeColorUrl(ct)
  }
}
function applyDetailPlayback() {
  const v = detailVideo.value
  if (v && Number.isFinite(Number(detailDraft.speed))) v.playbackRate = Number(detailDraft.speed)
}
function onDetailMeta() {
  onVideoMeta()
  applyDetailPlayback()
}
function toggleDetailZen() { detailZen.value = !detailZen.value }
function resetDetailParams() {
  detailDraft.eyePreset = 'orig'
  detailDraft.brightness = 0
  detailDraft.contrast = 0
  detailDraft.saturation = 0
  detailDraft.hue = 0
  detailDraft.speed = 1
  if (detailSyncDesktop.value) {
    activeEyePreset.value = 'orig'
    state.settings.brightness = 0
    state.settings.contrast = 0
    state.settings.saturation = 0
    state.settings.hue = 0
    state.settings.speed = 1
    ctl('brightness', 0); ctl('contrast', 0); ctl('saturation', 0); ctl('hue', 0); ctl('speed', 1)
    saveNow()
  }
  applyDetailPlayback()
  toast('已重置实时调参', 'ok')
}
function closeDetail() { closeModal('detail') }
function onPreviewPlayState(playing) { videoState.playing = !!playing }
function onPreviewMuteState(muted) { videoState.muted = !!muted }
function onPreviewSeek(t) { videoState.time = Number(t || 0) }
function onVideoTime() { if (detailVideo.value) videoState.time = detailVideo.value.currentTime || 0 }
function onVideoMeta() { if (detailVideo.value) { videoState.duration = detailVideo.value.duration || 0; videoState.playing = !detailVideo.value.paused } }
function fmtTime(t) {
  if (!isFinite(t) || t < 0) t = 0
  const m = Math.floor(t / 60), s = Math.floor(t % 60)
  return `${m}:${String(s).padStart(2, '0')}`
}
let applySerial = 0
let applyFinishTimer = 0
function dismissAppliedAfter(delay) {
  const request = applyState.reqId
  clearTimeout(applyFinishTimer)
  applyFinishTimer = setTimeout(() => {
    if (request === applyState.reqId) applyState.active = false
  }, delay)
}
function matchesApply(ev) {
  return applyState.active && ev.reqId === applyState.reqId && String(ev.id) === String(applyState.id)
}
const pendingApplies = new Map()
function cancelPendingApplies(monitor = -1) {
  for (const [target, timer] of pendingApplies) {
    if (monitor < 0 || target < 0 || target === monitor) {
      clearTimeout(timer)
      pendingApplies.delete(target)
    }
  }
}
function apply(it, monitor) {
  if (!it) return
  if (currentItem.value && currentItem.value.id && currentItem.value.id !== it.id) {
    previousItem.value = JSON.parse(JSON.stringify(currentItem.value))
  }
  clearTimeout(applyFinishTimer)
  const reqId = 'apply-' + (++applySerial)
  applyState.reqId = reqId
  applyState.active = true
  applyState.id = it.id
  applyState.title = displayTitle(it)
  applyState.percent = 0
  applyState.stage = '正在获取原始文件…'
  applyState.error = ''
  const payload = JSON.parse(JSON.stringify(it))
  const mon = monitor ?? -1
  applyState.monitor = mon
  cancelPendingApplies(mon)
  const timer = setTimeout(() => {
    pendingApplies.delete(mon)
    send({ cmd: 'apply', item: payload, monitor: mon, reqId })
  }, 220)
  pendingApplies.set(mon, timer)
}
function undoWallpaper() {
  if (!previousItem.value) return
  const target = previousItem.value
  previousItem.value = currentItem.value ? JSON.parse(JSON.stringify(currentItem.value)) : null
  if (target.kind === 'scene' && target.sceneId) {
    applyScene({ sceneId: target.sceneId, props: target.sceneProps || {}, monitor: -1 })
  } else {
    apply(target)
  }
  toast('已切回上一张壁纸', 'ok')
}
function disableAutoMute() {
  state.settings.autoMuteOther = false
  state.engine.autoMuted = false
  ctl('automute', false)
  scheduleSave()
  toast('已关闭「其他音频自动静音」，壁纸声音已恢复', 'ok')
}
function cleanMissingLibrary() {
  send({ cmd: 'library_clean_missing', paths: state.library.filter(it => it?.missing && it.localPath).map(it => it.localPath) })
}
/* ── v12: Mascot, Custom Themes, Custom Sources ── */
function prepareMascotImport() {
  if (themePet.value) pendingMascotImports.set(importKey.value, activeSkinKey.value)
}
function pickMascot() {
  prepareMascotImport()
  send({ cmd: 'mascot_pick', skin: importKey.value })
}
function clearMascot() {
  if (themePet.value) return setSkinOverride('mascotSource', 'theme')
  send({ cmd: 'mascot_clear', skin: currentMascotKey.value })
}
function dropMascot(payload) {
  if (!payload || !payload.base64) return
  send({ cmd: 'mascot_set_data', skin: payload.targetKey || importKey.value, ext: payload.ext || '.png', base64: payload.base64, dataUrl: payload.dataUrl || '' })
}
function openThemeBuilder(tab = 'create', editing = null) {
  themeBuilder.tab = tab
  themeBuilder.editing = editing ? JSON.parse(JSON.stringify(editing)) : null
  themeBuilder.open = true
}
function saveCustomTheme(themeObj, editingId) { send({ cmd: 'theme_save', theme: themeObj, editingId }) }
function importCustomTheme() { send({ cmd: 'theme_import' }) }
function importCustomThemeUrl(url) { if (url) send({ cmd: 'theme_import_url', url }) }
function submitThemeUrlModal() {
  const u = themeUrlModalInput.value.trim()
  if (!/^https:\/\//i.test(u)) { toast('链接导入仅支持 https:// 开头的主题 JSON 地址', 'error'); return }
  importCustomThemeUrl(u)
  themeUrlModalInput.value = ''
  themeUrlModalOpen.value = false
}
function exportThemeFile(payload) { send({ cmd: 'theme_export', filename: payload.filename || 'custom-theme', content: payload.content || '', theme: payload.theme || null }) }
function requestDeleteCustomTheme(id) {
  if (confirmDelThemeId.value === id) {
    confirmDelThemeId.value = ''
    clearTimeout(confirmDelThemeTimer)
    deleteCustomTheme(id)
    return
  }
  confirmDelThemeId.value = id
  clearTimeout(confirmDelThemeTimer)
  confirmDelThemeTimer = setTimeout(() => { confirmDelThemeId.value = '' }, 3000)
}
function deleteCustomTheme(id) {
  if (state.settings.skin === 'custom:' + id || state.settings.skin === id) updateSetting('skin', 'obsidian')
  send({ cmd: 'theme_delete', id })
}
function openThemeDir() { send({ cmd: 'theme_open_dir' }) }
function refreshThemes() { send({ cmd: 'theme_list' }); toast('已刷新本地主题目录', 'ok') }
function pickThemeMascot(themeId) { pickedThemeMascot.value = ''; send({ cmd: 'theme_pick_mascot', themeId: themeId || 'custom' }) }
function toggleBuiltinSource(id) {
  const cur = new Set(Array.isArray(state.settings.disabledSources) ? state.settings.disabledSources : [])
  if (cur.has(id)) cur.delete(id)
  else cur.add(id)
  if (cur.has('wallhaven') && cur.has('builtin:original') && !customSources.value.some(s => s?.id && s.enabled !== false)) {
    toast('请至少保留一个可用壁纸源', 'info')
    return
  }
  state.settings.disabledSources = [...cur]
  if (cur.has(state.settings.activeSource) && !temporaryCatalog.value) {
    switchActiveSource(enabledSourceOptions.value[0]?.value || 'builtin:original')
    return
  }
  scheduleSave()
}
function saveCustomSource(srcObj, editingId) { send({ cmd: 'source_save', source: srcObj, editingId }) }
function importCustomSource() { send({ cmd: 'source_import' }) }
function importCustomSourceUrl(url) { if (url) send({ cmd: 'source_import_url', url }) }
function exportCustomSource(payload) { send({ cmd: 'source_export', filename: payload.filename || 'custom-source', content: payload.content || '', source: payload.source || null }) }
function testCustomSource(srcObj) {
  sourceTestResult.value = null
  if (srcObj && srcObj.id) {
    sourceTestingIds[srcObj.id] = true
    delete sourceTestResultsById[srcObj.id]
  }
  send({ cmd: 'source_test', source: srcObj })
}
function deleteCustomSource(id) {
  send(Array.isArray(id) ? { cmd: 'source_delete', ids: id } : { cmd: 'source_delete', id })
}
function openSourcesDir() { send({ cmd: 'source_open_dir' }) }
function refreshSources() { send({ cmd: 'source_list' }); toast('已刷新本地壁纸源目录', 'ok') }
function pickSourceFolder() { send({ cmd: 'source_pick_folder' }) }
function downloadDirectUrl(payload) {
  if (!payload || !payload.url) return
  toast('正在解析并下载直链壁纸…', 'info')
  send({ cmd: 'download_url', url: payload.url, title: payload.title || '' })
}
function applyLocal() { send({ cmd: 'apply_local', path: '', kind: '' }) }
function downloadItem(it) {
  if (!it) return
  if (!it.builtinWallpaper) toast('开始下载壁纸，完成后自动加入本地库…', 'info')
  send({ cmd: 'download', item: JSON.parse(JSON.stringify(it)) })
}
function addToActivePlaylist(it) {
  if (!it) return
  initPlaylist()
  let p = pl.list.find((x) => x.active)
  if (!p) {
    p = { id: 'pl_' + Date.now(), name: '我的轮换列表', interval: 30, enabled: false, active: true, items: [] }
    pl.list.push(p)
  }
  if (p.items.some((x) => x.id === it.id)) {
    toast('这张壁纸已经在当前播放列表里', 'info')
    return
  }
  p.items.unshift(JSON.parse(JSON.stringify(it)))
  state.settings.playlists = JSON.parse(JSON.stringify(pl.list))
  state.settings.playlistId = p.id
  saveNow()
  toast('已加入当前播放列表', 'ok')
}
function openCtx(it, e) {
  if (!it) return
  ctx.item = it
  ctx.x = e.clientX
  ctx.y = e.clientY
  ctx.open = true
}
function onCtxSelect(it) {
  const item = ctx.item
  if (!item || !it) return
  if (it.key === 'apply') apply(item)
  else if (it.key === 'apply-monitor') apply(item, it.monitor)
  else if (it.key === 'detail') openDetail(item)
  else if (it.key === 'fav') toggleFav(item)
  else if (it.key === 'playlist') addToActivePlaylist(item)
  else if (it.key === 'download') downloadItem(item)
  else if (it.key === 'reveal') { if (item.localPath) send({ cmd: 'reveal_file', path: item.localPath }) }
  else if (it.key === 'multi') toggleSelected(item)
  else if (it.key === 'remove-selected') askRemove(selectedRows.value)
  else if (it.key === 'remove' || it.key === 'remove-trash') askRemove([item], it.key === 'remove-trash')
}
function hasDraggedFiles(e) {
  const dt = e && e.dataTransfer
  if (!dt) return false
  if (dt.types) return Array.from(dt.types).includes('Files')
  return !!(dt.files && dt.files.length)
}
function onDragEnter(e) {
  if (!hasDraggedFiles(e)) return
  e.preventDefault()
  dragCounter += 1
  dragActive.value = true
}
function onDragOver(e) {
  if (!hasDraggedFiles(e)) return
  e.preventDefault()
  if (e.dataTransfer) e.dataTransfer.dropEffect = 'copy'
  dragActive.value = true
}
function onDragLeave(e) {
  if (!hasDraggedFiles(e)) return
  e.preventDefault()
  dragCounter = Math.max(0, dragCounter - 1)
  if (!dragCounter) dragActive.value = false
}
function onDrop(e) {
  e.preventDefault()
  dragCounter = 0
  dragActive.value = false
  if (!hasDraggedFiles(e)) return
  const files = e.dataTransfer ? Array.from(e.dataTransfer.files || []) : []
  if (!files.length) {
    toast('没有识别到可导入的文件', 'info')
    return
  }
  const wv = window.chrome && window.chrome.webview
  if (wv && typeof wv.postMessageWithAdditionalObjects === 'function') {
    wv.postMessageWithAdditionalObjects(JSON.stringify({ cmd: 'drop_files' }), files)
  } else {
    toast(`已接收 ${files.length} 个拖放文件（桌面客户端中将直接静默导入本地壁纸库）`, 'ok')
  }
}
function toggleFav(it) {
  if (!it) return
  send({ cmd: 'fav', item: JSON.parse(JSON.stringify(it)) })
  if (isMock.value) toast(isFav(it) ? '已加入收藏' : '已取消收藏', 'ok')
}
function localImport() { send({ cmd: 'local_import' }) }
function openUrl(url) { if (url) send({ cmd: 'open_url', url }) }
function win(op) { send({ cmd: 'window', op }) }
function startResize(edge) {
  if (state.windowMaximized) return
  send({ cmd: 'window', op: 'resize', edge })
}
function onTitleDblClick(e) {
  if (e.button!==0||e.target.closest(windowControl)) return
  win('max')
}
function resetRecommended() {
  state.settings.energySave = true
  state.settings.autoMuteOther = true
  state.settings.webviewSleep = true
  ctl('energy', true)
  ctl('automute', true)
  scheduleSave()
  toast('已恢复推荐节能设置', 'ok')
}
function ctl(op, val = '') { send({ cmd: 'ctl', op, val }) }
function togglePause() { ctl('toggle', '') }
function toggleMute() { const nv = !state.settings.muted; state.settings.muted = nv; ctl('muted', nv) }
function setVolume(v) {
  const n = Math.max(0, Math.min(100, Number(v)))
  if (!Number.isFinite(n)) return
  const unmute = n > 0 && !!state.settings.muted
  if (!unmute && state.settings.volume === n) return
  state.settings.volume = n
  if (unmute) state.settings.muted = false
  send({ cmd: 'ctl', op: 'volume', val: n, unmute })
}
function setFit(v) { state.settings.fit = v; ctl('fit', v) }
function setSpeed(v) { state.settings.speed = Number(v); ctl('speed', Number(v)) }
function setColor(key, v) { activeEyePreset.value = ''; state.settings[key] = Number(v); ctl(key, Number(v)) }
function toggleTheme() {
  state.settings.theme = resolvedTheme.value === 'light' ? 'dark' : 'light'
  applyTheme(); saveNow()
}
const APPEARANCE_KEYS = new Set(['theme', 'accent', 'skin', 'fx', 'fxIntensity'])
const IMMEDIATE_SAVE_KEYS = new Set([
  'theme', 'skin', 'accent', 'accentAuto', 'webviewSleep', 'webviewSleepDelay',
  'sceneDeepSleep', 'sceneDeepSleepDelay', 'energySave', 'batteryPause',
  'autoCheckUpdate', 'maximizedPause', 'closeToTray', 'sceneFps', 'sceneInteractive', 'lastSeenVersion'
])
function dismissWhatsNew() {
  modal.whatsNew = false
}
function openWhatsNewPreview() {
  modal.settings = false
  modal.whatsNew = true
}
function openAboutFromWhatsNew() {
  dismissWhatsNew()
  settingsTab.value = 'about'
  modal.settings = true
}
function copyVersionInfo() {
  const parts = [`${state.appName} v${state.version}`]
  if (state.buildInfo.commit) parts.push(`Commit ${state.buildInfo.commit}`)
  if (state.buildInfo.buildTime) parts.push(`构建于 ${state.buildInfo.buildTime}`)
  const txt = parts.join(' · ')
  if (navigator.clipboard && navigator.clipboard.writeText) {
    navigator.clipboard.writeText(txt).then(() => toast(`已复制：${txt}`, 'ok')).catch(() => toast(txt, 'info'))
  } else {
    toast(txt, 'info')
  }
}
function updateSetting(key, val) {
  state.settings[key] = val
  if (APPEARANCE_KEYS.has(key)) applyTheme()
  if (IMMEDIATE_SAVE_KEYS.has(key)) saveNow()
  else scheduleSave()
}
function scheduleSave() {
  clearTimeout(saveTimer)
  saveTimer = setTimeout(() => { saveTimer = null; saveSettings() }, 220)
}
function setUsage(enabled) {
  if (!releaseChannel.value || !state.officialBuild) return
  if (typeof enabled !== 'boolean') return
  usagePromptHandled = true
  needsUsageChoice.value = false
  state.settings.usageOptIn = enabled
  send({cmd:'usage_consent',enabled})
}
function saveSettings() {
  const settings = JSON.parse(JSON.stringify(state.settings))
  // The dedicated smartcover control owns this field, not broad snapshots.
  delete settings.current
  delete settings.favorites
  delete settings.smartCover
  delete settings.usageOptIn
  delete settings.welcomePending
  delete settings.wallpaperCacheDir
  delete settings.previousCacheDirs
  delete settings.volume
  delete settings.muted
  send({ cmd: 'save_settings', settings })
}
function saveNow() { clearTimeout(saveTimer); saveTimer = null; saveSettings() }
function setAutostart(on) { state.settings.autostart = !!on; saveNow() }
function clearCache() { send({ cmd: 'cache_preview' }) }
function trimMemory() { send({ cmd: 'trim_memory' }) }
const activeSceneId = computed(() => {
  if (nowPlaying.value && nowPlaying.value.kind === 'scene') return nowPlaying.value.sceneId || ''
  const slot = (state.engine.slots || []).find((s) => s.mode === 'scene' && s.sceneId)
  return slot ? slot.sceneId : ''
})
function applyScene(payload) {
  if (!payload || !payload.sceneId) return
  if (currentItem.value && currentItem.value.id && currentItem.value.id !== 'scene:' + payload.sceneId) {
    previousItem.value = JSON.parse(JSON.stringify(currentItem.value))
  }
  const msg = { cmd: 'scene_apply', sceneId: payload.sceneId, monitor: payload.monitor == null ? -1 : payload.monitor }
  cancelPendingApplies(msg.monitor)
  if (msg.monitor < 0 || applyState.monitor < 0 || applyState.monitor === msg.monitor)
    applyState.active = false
  if (payload.props && typeof payload.props === 'object' && Object.keys(payload.props).length > 0) {
    msg.props = payload.props
  }
  send(msg)
}
function updateSceneProps(payload) {
  if (!payload || !payload.sceneId) return
  const edited = scenesList.value.find(sc => sc.id === payload.sceneId)
  if (edited) {
    if (payload.monitor >= 0) {
      edited.screenProps ||= {}
      edited.screenProps[payload.monitor] = { ...payload.props }
    } else {
      edited.savedProps = { ...payload.props }
      for (const key of Object.keys(edited.screenProps || {})) edited.screenProps[key] = { ...payload.props }
    }
  }
  send({ cmd: 'scene_update_props', sceneId: payload.sceneId, props: payload.props || {}, monitor: payload.monitor == null ? -1 : payload.monitor })
}
function saveScenePackage(payload) {
  if (!payload || !payload.scene) return
  const reqId = payload.reqId || ('save-' + (++sceneSaveSeq))
  const sceneKey = String(payload.scene.id || '').trim().toLowerCase()
  if (pendingSceneSaves.has(reqId) || [...pendingSceneSaves.values()].some(p => p.sceneKey === sceneKey)) {
    payload.onResult?.({ reqId, ok: false })
    toast('这份作品正在保存，请稍后再试', 'info')
    return
  }
  pendingSceneSaves.set(reqId, { sceneKey, applyAfter: !!payload.applyAfter, props: payload.props, onResult: payload.onResult })
  send({
    cmd: 'scene_save',
    reqId,
    scene: payload.scene,
    html: payload.html || '',
    bgLocalPath: payload.bgLocalPath || '',
    sourceSceneId: payload.sourceSceneId || '',
    ...(payload.props && Object.keys(payload.props).length ? { props: payload.props } : {})
  })
}
function resolveSceneImportConflict(payload) {
  if (!payload?.token || payload.token !== sceneImportConflict.value?.token) return
  send({ cmd: 'scene_import_resolve', token: payload.token, action: payload.action || 'cancel', newId: payload.newId || '' })
  importQueue.value.shift()
}
function importScenePackage(editAfter = false) { send({ cmd: 'scene_import', editAfter: editAfter === true }) }
function importSceneUrl(url) { if (url) send({ cmd: 'scene_import_url', url }) }
function exportScenePackage(sceneId) { send({ cmd: 'scene_export', sceneId }) }
function deleteScenePackage(sceneId) {
  if (previousItem.value && (previousItem.value.sceneId === sceneId || previousItem.value.id === 'scene:' + sceneId)) {
    previousItem.value = null
  }
  send({ cmd: 'scene_delete', sceneId })
}
function openSceneDir(sceneId) { send({ cmd: 'scene_open_dir', sceneId: sceneId || '' }) }
function readSceneCode(payload) {
  if (payload && typeof payload === 'object') {
    send({ cmd: 'scene_read_code', sceneId: payload.sceneId || '', reqId: payload.reqId || '' })
  } else if (payload) {
    send({ cmd: 'scene_read_code', sceneId: String(payload) })
  }
}
function pickSceneMedia() { send({ cmd: 'scene_pick_media' }) }
function previewSceneMedia(path) { if (path) send({ cmd: 'scene_preview_media', path }) }
function toggleSceneInteractive(on) { updateSetting('sceneInteractive', !!on) }
function setSceneFps(fps) { updateSetting('sceneFps', Number(fps) > 30 ? 60 : 30) }
// A fetched manifest alone is not a reminder. Report the actual dialog
// lifecycle so the native checker can preserve an active download offer.
watch(updateVisible, open => {
  if (updateState.latestVersion)
    send({ cmd: 'update_dialog', open, version: updateState.latestVersion })
}, { flush: 'post' })

function checkUpdateManual() {
  if (state.storeBuild) {
    send({ cmd: 'check_update', manual: true })
    return
  }
  if (!releaseChannel.value || portal.syncing || updateState.checking || updateState.downloading || updateState.verified) return
  portal.error = ''
  portal.syncing = true
  updateState.checking = true
  updateState.checkFailed = false
  updateState.statusText = '正在检查更新…'
  send({ cmd: 'check_update', manual: true })
}
const downloadPage = computed(() => {
  if (!officialOrigin.value || !['stable', 'beta'].includes(releaseChannel.value)) return ''
  return officialOrigin.value + '/download.html' + (releaseChannel.value === 'beta' ? '?channel=beta' : '')
})
function resetTransfer() {
  Object.assign(updateState, { downloading:false, verified:false, verifying:false, cancelled:false,
    installing:false, received:0, lanes:0, bytesPerSecond:0, percent:0, error:'' })
}
function cancelDownload() {
  if (updateState.installing || !(updateState.downloading || updateState.verified)) return
  send({ cmd: 'cancel_update' })
  resetTransfer()
  updateState.cancelled = true
}
function closeUpdate() {
  if (updateState.installing) return
  cancelDownload()
  modal.update = false
}
function downloadOnWebsite() {
  if (!downloadPage.value || updateState.installing) return
  cancelDownload()
  openUrl(downloadPage.value)
}
function installUpdate() {
  if (!updateState.verified || updateState.installing) return
  updateState.installing = true
  send({ cmd: 'install_update' })
}
function startDownloadUpdate() {
  if (updateState.downloading || updateState.verified || !updateState.downloadUrl) return
  resetTransfer()
  updateState.downloading = true
  updateState.percent = 0
  updateState.error = ''
  send({
    cmd: 'download_update',
    version: updateState.latestVersion,
    downloadUrl: updateState.downloadUrl,
    sha256: updateState.sha256
  })
}
function skipUpdateVersion() {
  if (!updateState.latestVersion) { modal.update = false; return }
  send({ cmd: 'skip_update_version', version: updateState.latestVersion })
  state.settings.skippedVersion = updateState.latestVersion
  modal.update = false
  toast(`已跳过 v${updateState.latestVersion}，可在设置中随时检查更新`, 'info')
}
function simSceneEnv(payload) { send({ cmd: 'scene_env_sim', enabled: !!(payload && payload.enabled), env: (payload && payload.env) || {} }) }
function refreshScenes() { send({ cmd: 'scene_list' }) }
function openDownloadDir() { send({ cmd: 'open_folder', path: state.settings.downloadDir || state.downloadDir || '' }) }
function pickFolder() { send({ cmd: 'pick_folder' }) }

function initPlaylist() {
  let arr = JSON.parse(JSON.stringify(state.settings.playlists || []))
  if (!arr.length) arr = [{ id: 'pl_' + Date.now(), name: '我的轮换列表', interval: 30, enabled: false, shuffle: false, active: true, items: [] }]
  if (!arr.some((p) => p.active)) arr[0].active = true
  pl.list = arr.map((p) => ({ shuffle: false, ...p, items: p.items || [] }))
  pl.cur = Math.max(0, arr.findIndex((p) => p.active))
}
function plNew() {
  pl.list.push({ id: 'pl_' + Date.now(), name: `播放列表 ${pl.list.length + 1}`, interval: 30, enabled: false, shuffle: false, active: !pl.list.some((p) => p.active), items: [] })
  pl.cur = pl.list.length - 1
}
function plDelete() {
  if (pl.list.length <= 1) { pl.list[0].items = []; return }
  const wasActive = pl.list[pl.cur] && pl.list[pl.cur].active
  pl.list.splice(pl.cur, 1)
  pl.cur = Math.min(pl.cur, pl.list.length - 1)
  if (wasActive && pl.list[0]) pl.list[0].active = true
}
function plSetActive() { pl.list.forEach((p, i) => { p.active = i === pl.cur }) }
function plAddPool(pool) {
  const p = curPl.value; if (!p) return
  let added = 0
  for (const it of pool) {
    if (!it || p.items.some((x) => x.id === it.id)) continue
    p.items.push(JSON.parse(JSON.stringify(it))); added++
  }
  toast(added ? `已加入 ${added} 张壁纸` : '没有可添加的新壁纸', added ? 'ok' : 'info')
}
function plAddFav() { plAddPool(state.favorites) }
function plAddLib() { plAddPool(state.library) }
function plRemove(i) { if (curPl.value) curPl.value.items.splice(i, 1) }
function plMove(i, d) {
  const arr = curPl.value && curPl.value.items; if (!arr) return
  const j = i + d; if (j < 0 || j >= arr.length) return
  const [x] = arr.splice(i, 1); arr.splice(j, 0, x)
}
function savePlaylist() {
  const bad = pl.list.find((p) => p.enabled && (!p.items || !p.items.length))
  if (bad) {
    toast('请先添加至少 1 张壁纸', 'error')
    return
  }
  state.settings.playlists = JSON.parse(JSON.stringify(pl.list))
  const act = pl.list.find((p) => p.active)
  state.settings.playlistId = act ? act.id : ''
  saveNow()
  closeModal('playlist')
  toast('播放列表已保存，自动轮换即刻生效', 'ok')
}

function initRules() {
  rulesDraft.value = JSON.parse(JSON.stringify(state.settings.rules || []))
  rulesNewExe.value = ''
  rulesNewAction.value = 'pause'
  rulesProcesses.value = []
  send({ cmd: 'list_processes' })
}
function rulesAdd() {
  const exe = rulesNewExe.value.trim()
  if (!exe) { toast('先选择一个运行中的程序', 'info'); return }
  if (rulesDraft.value.some((r) => normalize(r.exe) === normalize(exe))) { toast('这个程序已经有规则了', 'info'); return }
  rulesDraft.value.push({ exe, action: rulesNewAction.value })
}
function saveRules() {
  state.settings.rules = JSON.parse(JSON.stringify(rulesDraft.value))
  saveNow()
  closeModal('rules')
  toast('应用规则已保存', 'ok')
}

function openDiagnostics() { diag.value = null; send({ cmd: 'diagnostics' }) }
function remount() { send({ cmd: 'remount' }); toast('正在重新挂载桌面层…', 'info'); setTimeout(openDiagnostics, 500) }

function openSpot() {
  spotQ.value = ''
  spotIndex.value = 0
  if (modal.detail) closeModal('detail')
  modal.spotlight = true
  nextTick(() => { if (spotInput.value) spotInput.value.focus() })
}
watch(spotQ, () => { spotIndex.value = 0 })
watch(spotItems, (v) => { if (spotIndex.value >= v.length) spotIndex.value = Math.max(0, v.length - 1) })

/* topo */
function topoBounds() {
  const ms = state.monitors
  if (!ms.length) return { minX: 0, minY: 0, w: 1, h: 1 }
  const minX = Math.min(...ms.map((m) => m.x)), minY = Math.min(...ms.map((m) => m.y))
  const maxX = Math.max(...ms.map((m) => m.x + m.w)), maxY = Math.max(...ms.map((m) => m.y + m.h))
  return { minX, minY, w: Math.max(1, maxX - minX), h: Math.max(1, maxY - minY) }
}
function topoScreenStyle(m) {
  const b = topoBounds()
  const layout = layoutDialog('topo')
  const viewport = galleryLayout.width.value
  const panelW = layout ? Math.min(layout.width, viewport - (viewport <= 860 ? 16 : 48)) : 760
  const stageW = layout ? Math.max(170, Math.min(760, panelW - 72)) : 760
  const pad = layout ? Math.max(10, Math.min(26, Math.floor(stageW * .035))) : 26
  const availW = stageW - pad * 2, availH = (layout && viewport <= 860 ? 220 : 280) - pad * 2
  const scale = Math.min(availW / b.w, availH / b.h)
  const w = Math.max(layout ? 32 : 56, m.w * scale), h = Math.max(layout ? 30 : 40, m.h * scale)
  return { left: `${pad + (m.x - b.minX) * scale}px`, top: `${pad + (m.y - b.minY) * scale}px`, width: `${w}px`, height: `${h}px` }
}
function applyTopo() {
  if (!topoPick.value) { toast('先在上方选择一张壁纸', 'info'); return }
  apply(topoPick.value, topoSelected.value)
}

/* viewport autoplay: keep only the 4-6 video cards nearest the center alive */
function setupAutoplay() {
  if (io) { io.disconnect(); io = null }
  if (state.settings.previewAuto !== 'auto' || state.view === 'settings' || !gridEl.value || document.hidden) {autoPlayIds.value=[];return}
  const cards = Array.from(gridEl.value.querySelectorAll('.card.is-video'))
  if (!cards.length) {autoPlayIds.value=[];return}
  const ratios = new Map()
  const maxN = 3
  io = new IntersectionObserver((entries,source) => {
    if(source!==io)return
    for (const en of entries) {
      const id = en.target.dataset.id
      if (!id) continue
      if (en.isIntersecting) ratios.set(id, en.intersectionRatio)
      else ratios.delete(id)
    }
    autoPlayIds.value = [...ratios.entries()]
      .filter(([, r]) => r > 0.1)
      .sort((a, b) => b[1] - a[1])
      .slice(0, maxN)
      .map(([id]) => id)
  }, { root: scrollEl.value || null, rootMargin: '60px 0px', threshold: [0, 0.1, 0.35, 0.6, 0.85, 1] })
  cards.forEach((c) => io.observe(c))
}

function onImageError(e) { e.target.style.opacity = '0' }
function mockBoot() {
  if (window.chrome && window.chrome.webview) return
  isMock.value = true
  onEvent(JSON.parse(JSON.stringify(MOCK_BOOT)))
  state.loading = false
}

watch(
  () => [state.settings.previewAuto, state.kind, state.view, listItems.value.length, state.loading, vStartRow.value, vEndRow.value],
  () => nextTick(setupAutoplay)
)
onMounted(()=>document.addEventListener('visibilitychange',setupAutoplay))
watch(gridEl, (el, oldEl) => {
  if (oldEl && vResizeObs) vResizeObs.unobserve(oldEl)
  if (el) {
    if (vResizeObs) vResizeObs.observe(el)
    measureVirtualGrid()
  }
})
watch(scrollEl, (el, oldEl) => {
  if (oldEl && vResizeObs) vResizeObs.unobserve(oldEl)
  if (el) {
    if (vResizeObs) vResizeObs.observe(el)
    measureVirtualGrid()
  }
})
watch(
  () => [listItems.value.length, gridCols.value, cardKindKey.value, state.view, heroCollapsed.value, sidebarCollapsed.value, layoutSelected.value, layoutProfile.value?.name, gridLayoutMetrics.value?.ratio, gridLayoutMetrics.value?.caption, gridLayoutMetrics.value?.gap],
  () => nextTick(measureVirtualGrid)
)
watch(
  () => [isInfinite.value, state.view, state.kind, state.filter, state.q, state.loading, state.loadingMore, state.page, state.items.length, state.pages, state.hasMore],
  () => nextTick(setupSentinel)
)
watch(
  () => [detailDraft.speed, detailDraft.brightness, detailDraft.contrast, detailDraft.saturation, detailDraft.hue, detailItem.value && detailItem.value.id],
  () => nextTick(applyDetailPlayback)
)
onErrorCaptured((err) => {
  console.error('[UI ErrorBoundary]', err)
  if (modal.detail) closeDetail()
  toast('预览遇到异常，已安全恢复', 'error')
  return false
})

function preventWindowDrop(e) { e.preventDefault() }
const darkMql = window.matchMedia ? window.matchMedia('(prefers-color-scheme: dark)') : null
function onSystemThemeChange(e) {
  systemDark.value = !!(e && e.matches)
  applyTheme()
}

function onDocVisibilityChange() {
  if (document.hidden) {
    releaseAllDomVideos()
  } else {
    resumeQuota()
    autoFillAllowed = true
    nextTick(() => {
      if (isInfinite.value) setupSentinel()
      setupAutoplay()
    })
  }
}

function onBeforeUnloadFlush() {
  if (saveTimer) saveNow()
}

onMounted(() => {
  try { sidebarCollapsed.value = localStorage.getItem('ccwall.sidebar') === '1' } catch (err) {}
  try { heroCollapsed.value = localStorage.getItem('ccwall.heroCollapsed') === '1' } catch (err) {}
  window.addEventListener('dragover', preventWindowDrop)
  window.addEventListener('drop', preventWindowDrop)
  window.addEventListener('keydown', onKey)
  window.addEventListener('beforeunload', onBeforeUnloadFlush)
  document.addEventListener('click', onDocClick, true)
  document.addEventListener('visibilitychange', onDocVisibilityChange)
  window.addEventListener('focus', resumeQuota)
  window.__ccEvent = onEvent
  const w = window.chrome && window.chrome.webview
  if (w) {
    w.addEventListener('message', (e) => {
      try { onEvent(typeof e.data === 'string' ? JSON.parse(e.data) : e.data) } catch (err) { console.error(err) }
    })
    send({ cmd: 'boot' })
  } else {
    mockBoot()
    state.booted = true
  }
  if (darkMql) darkMql.addEventListener('change', onSystemThemeChange)
  sunTimer = setInterval(() => {
    sunTick.value = Date.now()
    if (activeCustomSourceObj.value?.account && state.view === 'discover' && !document.hidden &&
        lastSync && !statusReq && !quotaReq && (new Date(lastSync).toDateString() !== new Date().toDateString() ||
          (separateStatus.value && Date.now() - lastSync >= 600000))) refreshQuota()
    if (state.settings.theme === 'auto_sun') applyTheme()
  }, 60000)
  if (typeof ResizeObserver !== 'undefined') {
    vResizeObs = new ResizeObserver(() => measureVirtualGrid())
    nextTick(() => {
      if (scrollEl.value) vResizeObs.observe(scrollEl.value)
      if (gridEl.value) vResizeObs.observe(gridEl.value)
      measureVirtualGrid()
    })
  } else {
    nextTick(measureVirtualGrid)
  }
  nextTick(setupAutoplay)
})
onBeforeUnmount(() => {
  clearTimeout(quotaTimer)
  clearTimeout(statusTimeout)
  window.removeEventListener('focus', resumeQuota)
  clearTimeout(ambientTimer)
  if (vResizeObs) { vResizeObs.disconnect(); vResizeObs = null }
  if (saveTimer) saveNow()
  window.removeEventListener('dragover', preventWindowDrop)
  window.removeEventListener('drop', preventWindowDrop)
  window.removeEventListener('keydown', onKey)
  window.removeEventListener('beforeunload', onBeforeUnloadFlush)
  document.removeEventListener('click', onDocClick, true)
  document.removeEventListener('visibilitychange', onDocVisibilityChange)
  if (darkMql) darkMql.removeEventListener('change', onSystemThemeChange)
  clearInterval(sunTimer)
  clearTimeout(searchTimer); clearTimeout(saveTimer)
  cancelPendingApplies()
  clearTimeout(applyFinishTimer)
  clearTimeout(autoRetryTimer)
  clearTimeout(confirmDelThemeTimer)
  clearTimeout(previewResumeTimer)
  clearTimeout(ambientTimer)
  document.removeEventListener("visibilitychange", setupAutoplay)
  cancelAnimationFrame(scrollRaf)
  if (io) { io.disconnect(); io = null }
  if (sentinelIo) { sentinelIo.disconnect(); sentinelIo = null }
})
</script>

<template>
  <div
    class="shell"
    :class="{ 'sidebar-collapsed': !layoutActive && compactSidebar, 'gl-layout-switching': layoutSwitching, 'is-creator': state.view === 'creator' && !layoutActive && !welcomeOpen, 'touring': welcomeOpen, 'drag-over': dragActive }"
    :style="layoutRootStyle"
    :data-gl-active="layoutActive ? layoutSelected.id : undefined"
    :data-gl-v2="layoutV2 ? 'yes' : undefined"
    :data-gl-view="layoutV2 ? state.view : undefined"
    :data-gl-density="layoutV2 && layoutActive ? layoutViewDoc.layout.density : undefined"
    :data-gl-profile="layoutProfile?.name"
    :data-gl-nav="layoutProfile?.nav"
    :data-gl-sidebar="layoutProfile?.sidebar"
    :data-gl-nav-style="layoutActive ? layoutViewDoc.layout.navigation.style : undefined"
    :data-gl-search="layoutActive ? layoutViewDoc.layout.search.variant : undefined"
    :data-gl-hero="layoutActive ? layoutViewDoc.layout.carousel.variant : undefined"
    :data-gl-hero-controls="layoutActive ? layoutViewDoc.layout.carousel.controls : undefined"
    :data-gl-dots="layoutActive && !layoutViewDoc.layout.carousel.showDots ? 'hidden' : undefined"
    :data-gl-intro="layoutProfile?.introAlign"
    :data-gl-card="gridLayoutMetrics?.variant"
    :data-gl-font="layoutActive || layoutV2 ? layoutSelected.tokens?.font.preset : undefined"
    :data-gl-palette="layoutActive || layoutV2 ? palette?.colorScheme : undefined"

    @dragstart.prevent
    @dragenter="onDragEnter"
    @dragover="onDragOver"
    @dragleave="onDragLeave"
    @drop="onDrop"
  >
    <div class="ambient" aria-hidden="true" :style="ambientStyle"></div>
    <div class="grain" aria-hidden="true"></div>
    <SkinDecor :skin="decorSkin" place="stage" />
    <div v-if="layoutActive" class="gl-title-gap" aria-hidden="true" @mousedown="startTitleDrag" @dblclick="onTitleDblClick"></div>
    <template v-if="!state.windowMaximized">
      <div v-for="edge in ['top','bottom','left','right','tl','tr','bl','br']" :key="edge"
        class="resize-edge" :class="'edge-'+edge" aria-hidden="true" @mousedown.left.prevent="startResize(edge)"></div>
    </template>

    <header class="titlebar" @mousedown="startTitleDrag" @dblclick="onTitleDblClick">
      <div class="brand">
        <div class="brand-logo-wrap">
          <SkinDecor :skin="decorSkin" place="brand" />
          <div class="brand-logo"><img :src="appIcon" :alt="state.appName" draggable="false" /></div>
        </div>
        <div class="brand-txt">
          <span class="brand-name">{{ state.appName }}</span>
        </div>
        <button v-if="!layoutActive" class="tb-chip sidebar-toggle" title="收起 / 展开侧栏" @click="toggleSidebar">
          <MenuOutline class="ico" />
        </button>
      </div>
      <GallerySearch v-if="showTopSearch && (!layoutActive || layoutProfile.search==='header')" v-bind="gallerySearchProps" @update:model-value="state.q=$event" @focus="searchFocused=true" @blur="onSearchBlur" @input="onSearchInput" @clear="clearSearch" @clear-history="clearSearchHistory" @pick-tag="pickHotTag"/>
      <div v-else-if="!layoutActive" class="search-spacer"></div>
      <div class="tb-right">
        <button v-if="toolsMenu" ref="toolButton" class="tb-chip gl-more" aria-controls="gallery-tools" :aria-expanded="toolsOpen" title="更多工具" @click="toolsOpen=!toolsOpen"><MenuOutline class="ico"/>更多</button>
        <button class="tb-chip" data-tour="random" title="手气不错 · 随机换一张壁纸" @click="randomSurpriseWallpaper">
          <SparklesOutline class="ico" />
        </button>
        <button class="tb-chip" title="快速换肤 / 主题工坊" @click="openModal('appearance')">
          <ColorPaletteOutline class="ico" />
        </button>
        <button class="tb-chip" title="切换深浅主题" @click="toggleTheme">
          <component :is="themeIcon" class="ico" />
        </button>
        <button class="tb-chip tb-preferences" data-tour="preferences" title="设置" aria-label="设置" aria-haspopup="dialog" @click="setView('settings')">
          <SettingsOutline class="ico" aria-hidden="true" />
        </button>
        <div class="win-btns">
          <button class="win-btn" title="最小化" @click="win('min')"><RemoveOutline class="ico" /></button>
          <button class="win-btn" title="最大化" @click="win('max')"><SquareOutline class="ico" /></button>
          <button class="win-btn close" title="关闭" @click="win('close')"><CloseOutline class="ico" /></button>
        </div>
      </div>
      <SkinDecor :skin="decorSkin" place="titlebar" />
    </header>

    <!-- Trusted gallery navigation: all original actions preserved. -->
    <nav v-if="layoutActive" class="gl-nav gl-panel" aria-label="主导航">
      <button v-for="n in layoutNavItems" :key="n.key" class="gl-nav-button" :class="{active:n.key === 'settings' ? modal.settings : state.view===n.key}" :title="n.label" :data-gl-nav-key="n.key" :data-tour="n.key" @click="setView(n.key)">
        <component :is="n.icon" class="ico"/><span>{{n.label}}</span><i v-if="navCount(n.key)">{{navCount(n.key)}}</i>
      </button>
    </nav>
    <aside v-if="layoutActive" v-show="!toolsMenu || toolsOpen || guideStep?.tool" id="gallery-tools" class="gl-tools gl-panel" :class="{'gl-tools-menu':toolsMenu}" @click="toolsOpen=false" :aria-label="layoutV2 ? '主界面侧栏和工作台' : '探索侧栏和工作台'">
      <div v-if="layoutProfile.search==='sidebar' && showTopSearch" class="gl-search-slot"><GallerySearch v-bind="gallerySearchProps" @update:model-value="state.q=$event" @focus="searchFocused=true" @blur="onSearchBlur" @input="onSearchInput" @clear="clearSearch" @clear-history="clearSearchHistory" @pick-tag="pickHotTag"/></div>
      <template v-if="layoutProfile.sidebar!=='none'">
        <section v-for="section in layoutViewDoc.layout.sidebar.sections.filter(key=>!layoutV2||key!=='categories')" :key="section" class="gl-side-section">
          <template v-if="section==='categories' && state.view==='discover' && (activeCustomCategories.length)">
            <div class="gl-side-heading">壁纸分类</div>
            <button v-for="cat in activeCustomCategories.slice(0,7)" :key="cat.id" class="gl-tool-item" :class="{active:activeCustomCatId===cat.id}" @click="selectCustomCategory(cat.id)">{{cat.label}}</button>
          </template>
          <template v-else-if="section==='categories' && (state.view==='favorites'||state.view==='library')">
            <div class="gl-side-heading">媒体筛选</div>
            <button v-for="f in filters" :key="f.key" class="gl-tool-item" :class="{active:state.filter===f.key}" @click="state.filter=f.key">{{f.label}}</button>
          </template>
          <template v-else-if="section==='sources' && state.view==='discover'">
            <div class="gl-side-heading">当前资源</div>
            <button class="gl-tool-item" @click="openModal('sources')"><CloudDownloadOutline class="ico"/><span>{{activeSourceLabel}}</span></button>
          </template>
          <template v-else-if="section==='collection'">
            <div class="gl-side-heading">我的资料</div>
            <button class="gl-tool-item" @click="setView('favorites')"><HeartOutline class="ico"/><span>我的收藏</span><i>{{navCount('favorites')}}</i></button>
            <button class="gl-tool-item" @click="setView('library')"><FolderOpenOutline class="ico"/><span>本地壁纸</span><i>{{navCount('library')}}</i></button>
          </template>
          <template v-else-if="section==='status'">
            <div class="gl-side-heading">当前壁纸</div>
            <div class="gl-side-status">{{nowPlaying ? displayTitle(nowPlaying) : '尚未设置'}}</div>
          </template>
        </section>
      </template>
      <div class="gl-tool-group">
        <div v-if="layoutProfile.sidebar!=='none'" class="gl-side-heading">工作台</div>
        <button v-for="n in toolNav" :key="n.key" class="gl-tool-item" :title="n.label" :data-gl-tool-key="n.key" :data-tour="n.key" @click="openModal(n.key)"><component :is="n.icon" class="ico"/><span>{{n.label}}</span></button>
        <button class="gl-tool-item gl-restore" title="恢复经典布局" @click="chooseGalleryLayout(null)"><RefreshOutline class="ico"/><span>经典布局</span></button>
      </div>
    </aside>
    <!-- classic sidebar -->
    <aside v-else class="sidebar" :class="{ collapsed: compactSidebar }">
      <div class="nav-label">浏览</div>
      <button v-for="n in mainNav" :key="n.key" class="nav-item" :data-tour="n.key" :class="{ active: n.key === 'settings' ? modal.settings : state.view === n.key }" :title="n.label" @click="setView(n.key)">
        <span class="nav-ico-box"><component :is="n.icon" class="ico" /></span>
        <span class="nav-text">{{ n.label }}</span>
        <span v-if="navCount(n.key)" class="nav-badge">{{ navCount(n.key) }}</span>
      </button>

      <div class="nav-label" style="margin-top: 8px">工作台</div>
      <button v-for="n in toolNav" :key="n.key" class="nav-item" :data-tour="n.key" :title="n.label" @click="openModal(n.key)">
        <span class="nav-ico-box"><component :is="n.icon" class="ico" /></span>
        <span class="nav-text">{{ n.label }}</span>
        <component :is="ChevronForwardOutline" class="acts" />
      </button>

      <div class="nav-spacer"></div>
      <SkinMascot
        v-if="mascotReady"
        :key="currentMascotKey + '/' + mascotSource + '/' + currentMascotSrc"
        :pet="themePet"
        :can-swap="canSwapPet"
        :upload-key="importKey"
        :skin="effectiveSkinKey"
        :mascot-key="currentMascotKey"
        :collapsed="compactSidebar"
        :status-text="mascotLiveStatus"
        :custom-src="currentMascotSrc"
        :custom-fit="currentMascotFit"
        :custom-title="currentMascotTitle"
        :custom-sub="currentMascotSub"
        :custom-speech="currentMascotSpeech"
        :perf="perf"
        :weather="sceneWeather"
        @open-workshop="openModal('appearance')"
        @pick-mascot="pickMascot"
        @clear-mascot="clearMascot"
        @drop-mascot="dropMascot"
        @start-import="prepareMascotImport"
        @toggle-source="toggleMascotSource"
        @change-fit="setSkinOverride('mascotFit', $event)"
        @trim-memory="trimMemory"
      />
      <div v-else class="skin-mascot ms-pending" :class="{ collapsed: compactSidebar }" aria-hidden="true"/>
    </aside>

    <!-- main -->
    <main class="main">
      <CreatorStudio ref="creatorRef"
        v-if="state.view === 'creator'"
        :scenes="scenesList" :imported-for-edit="importedForEdit"
        :layout-config="layoutCreatorConfig"
        :layout-tokens="layoutTokens"
        :active-scene-id="activeSceneId"
        :focus-scene-id="creatorFocusSceneId"
        :weather="sceneWeather"
        :scene-interactive="state.settings.sceneInteractive !== false"
        :scene-fps="Number(state.settings.sceneFps || 30)"
        :app-muted="!!state.settings.muted"
        :app-volume="Number(state.settings.volume || 0)"
        @desktop-sound="state.settings.muted || !state.settings.volume ? setVolume(Number(state.settings.volume) || 45) : toggleMute()"
        :picked-media="pickedSceneMedia"
        :scene-code="sceneCodeData"
        :import-conflict="sceneImportConflict"
        :library="state.library"
        :monitors="state.monitors"
        :engine-slots="state.engine.slots || []" :hardware-state="hardwareAccessState" :audio-state="audioAccessState" :hardware-host-visible="hardwareHostVisible"
        @hardware-access="send($event)" @audio-access="send($event)"
        @apply-scene="applyScene"
        @update-props="updateSceneProps"
        @save-scene="saveScenePackage"
        @resolve-import-conflict="resolveSceneImportConflict"
        @import-scene="importScenePackage"
        @import-scene-url="importSceneUrl"
        @export-scene="exportScenePackage"
        @delete-scene="deleteScenePackage"
        @open-dir="openSceneDir"
        @read-code="readSceneCode"
        @pick-media="pickSceneMedia"
        @preview-media="previewSceneMedia"
        @toggle-interactive="toggleSceneInteractive"
        @set-scene-fps="setSceneFps"
        @sim-env="simSceneEnv"
        @refresh-scenes="refreshScenes"
        @clear-focus="creatorFocusSceneId = ''"
        @exit-creator="exitCreator"
        @subview-change="creatorSubView = $event"
        @toast="toast"
      />
      <template v-else>
        <div ref="outerScroll" :class="flowGallery?'scroll gl-flow':'gl-passthrough'" @scroll.passive="onScroll" @wheel.passive="onUserScroll" @touchmove.passive="onUserScroll">
        <header class="main-head" :class="{ 'has-filter-bar': hasFilterBar, 'shafa-library': shafaLibrary }">
          <ShafaStory v-if="shafaLibrary" :title="headTitle" :subtitle="headSub">
            <button v-if="missingLibraryCount" class="btn ghost" @click="cleanMissingLibrary">
              <TrashOutline class="ico" />清理失效 ({{ missingLibraryCount }})
            </button>
            <button class="btn primary" data-tour="import" @click="localImport"><AddOutline class="ico" />导入本地</button>
          </ShafaStory>
          <div v-else class="main-head-row1">
            <div class="main-head-brand">
              <div class="eyebrow">{{ viewEyebrow }}</div>
              <h1 class="head-title">{{ headTitle }}</h1>
              <SourcePillPicker
                v-if="state.view === 'discover'"
                :model-value="activeSourceId"
                :options="enabledSourceOptions"
                :stat-text="sourcePillStat"
                :full-tip="sourcePillTip"
                @update:model-value="switchActiveSource"
                @manage="openModal('sources')"
              />
              <div v-else class="head-sub">{{ headSub }}</div>
              <button v-if="state.view === 'discover' && temporaryCatalog" class="btn sm exit-catalog"
                title="回到之前的壁纸源" @click="switchActiveSource(state.settings.activeSource)">退出临时浏览</button>
              <SourceAccount v-if="state.view === 'discover' && (activeCustomSourceObj)"
                ref="sourcePanel" :key="activeSourceId" :source="activeCustomSourceObj"
                :info="sourceAccess" @send="send" @refresh="refreshQuota()" @clear="clearSourceCreds" @manual="manualLogin" />
            </div>
            <div class="head-right">
              <button v-if="state.view === 'library' && missingLibraryCount > 0" class="btn ghost" @click="cleanMissingLibrary">
                <TrashOutline class="ico" />清理失效 ({{ missingLibraryCount }})
              </button>
              <button v-if="state.view === 'discover' && (heroItem || heroCollapsed)" class="btn ghost hero-toggle" @click="toggleHero">
                <ArrowUpOutline v-if="!heroCollapsed" class="ico" /><ArrowDownOutline v-else class="ico" />
                {{ heroCollapsed ? '展开精选' : '收起精选' }}
              </button>
              <button class="btn primary" data-tour="import" @click="localImport"><AddOutline class="ico" />导入本地</button>
            </div>
          </div>

          <div v-if="layoutActive && layoutProfile.search==='inline' && showTopSearch" class="gl-search-slot"><GallerySearch v-bind="gallerySearchProps" @update:model-value="state.q=$event" @focus="searchFocused=true" @blur="onSearchBlur" @input="onSearchInput" @clear="clearSearch" @clear-history="clearSearchHistory" @pick-tag="pickHotTag"/></div>
          <div v-if="hasFilterBar" class="source-filter-bar" :class="{ 'library-actions': state.view === 'library' }">
            <div v-if="state.view === 'library' && selectableRows.length" class="library-batch">
              <button v-if="!selectingLibrary" class="btn sm" title="也可按住 Ctrl 或 Shift 点选壁纸" @click="selectingLibrary = true">
                <GridOutline class="ico" />多选
              </button>
              <template v-else>
                <span aria-live="polite">已选 {{ selectedRows.length }} 张</span>
                <button class="btn sm" @click="selectedAll ? resetSelection(false) : selectAllLibrary()">{{ selectedAll ? '取消全选' : '全选' }}</button>
                <button class="btn sm danger" :disabled="!selectedRows.length" @click="askRemove(selectedRows)"><TrashOutline class="ico" />删除</button>
                <button class="btn sm ghost" @click="resetSelection()">取消</button>
              </template>
            </div>
            <div ref="catScrollEl" class="cat-scroll-track" @wheel.prevent="onCatWheel">
              <!-- 开放源 ccwall-source/v1 动态分类胶囊 -->
              <div v-if="state.view === 'discover' && activeCustomCategories.length" class="seg cat-pill-seg">
                <button
                  v-for="cat in activeCustomCategories"
                  :key="cat.id"
                  :class="{ on: (activeCustomCatId || activeCustomCategories[0].id) === cat.id }"
                  @click="selectCustomCategory(cat.id); catPopoverOpen = false"
                >
                  {{ cat.label }}
                </button>
              </div>
            </div>
            <!-- 超过 7 个分类时右侧固定「全部分类 ▾」面板按钮 -->
            <div v-if="state.view === 'discover' && activeCustomCategories.length > 7" class="cat-all-wrap">
              <button class="btn sm ghost cat-all-btn" :class="{ on: catPopoverOpen }" @click="catPopoverOpen = !catPopoverOpen">
                <span>全部分类</span><ChevronDownOutline class="ico" />
              </button>
              <div v-if="catPopoverOpen" class="cat-all-popover" @click.stop>
                <div class="cat-all-head">
                  <b>全部 {{ activeCustomCategories.length }} 个分类</b>
                  <button class="mini-btn" @click="catPopoverOpen = false"><CloseOutline class="ico" /></button>
                </div>
                <div class="cat-all-grid">
                  <button
                    v-for="cat in activeCustomCategories"
                    :key="'pop-' + cat.id"
                    class="cat-all-chip"
                    :class="{ on: (activeCustomCatId || activeCustomCategories[0].id) === cat.id }"
                    @click="selectCustomCategory(cat.id); catPopoverOpen = false"
                  >{{ cat.label }}</button>
                </div>
              </div>
            </div>
            <!-- 开放源 ccwall-source/v1 动态筛选器 -->
            <div v-if="state.view === 'discover' && activeCustomFiltersSchema.length" class="filter-bar-extras">
              <template v-for="fl in activeCustomFiltersSchema" :key="fl.key">
                <CustomSelect
                  v-if="fl.type === 'select'"
                  :model-value="activeCustomFilters[fl.key]"
                  :options="(fl.options || []).map((o) => typeof o === 'object' ? o : { value: o, label: o })"
                  width="120px"
                  @update:model-value="updateCustomFilter(fl.key, $event)"
                />
                <button
                  v-else-if="fl.type === 'toggle'"
                  class="btn sm"
                  :class="{ primary: !!activeCustomFilters[fl.key] }"
                  @click="updateCustomFilter(fl.key, !activeCustomFilters[fl.key])"
                >{{ fl.label }}</button>
              </template>
            </div>
            <!-- 媒体类型筛选 -->
            <div v-if="showBuiltinMediaFilter" class="seg" style="flex:none">
              <button v-for="f in filters" :key="f.key" :class="{ on: state.filter === f.key }" @click="state.filter = f.key; state.view === 'discover' && loadPage(1)">{{ f.label }}</button>
            </div>
          </div>
        </header>

        <div ref="innerScroll" :class="flowGallery?'gl-passthrough':'scroll'" @scroll.passive="onScroll">
          <section
            v-if="state.view === 'discover' && heroItem && (!state.loading || heroItem.kind === 'scene')"
            class="hero-wrap"
            :class="{ 'is-collapsed': heroCollapsed }"
          >
            <div class="hero-clip">
              <div class="hero-stage" :class="{ 'studio-feature':heroItem.kind==='scene' }" :key="heroItem.id" :style="heroParallax" @click="openDetail(heroItem, $event)">
                <video
                  v-if="heroItem.isVideo && videoSrc(heroItem) && allowInlineVideo(heroItem) && (state.settings.cardPreview || 'auto') === 'auto' && !heroCollapsed"
                  class="hero-media"
                  :src="videoSrc(heroItem)"
                  :poster="thumbSrc(heroItem)"
                  muted
                  loop
                  autoplay
                  playsinline
                  preload="metadata"
                ></video>
                <img
                  v-else
                  class="hero-media"
                  :src="(heroItem.isVideo ? thumbSrc(heroItem) : previewSrc(heroItem)) || thumbSrc(heroItem)"
                  :style="heroItem.position ? { objectPosition: heroItem.position } : undefined"
                  :alt="displayTitle(heroItem)"
                  draggable="false"
                  @error="onHeroImageError(heroItem, $event)"
                />
                <div class="hero-shade"></div>
                <div class="hero-copy">
                  <span v-if="heroItem.kind === 'scene'" class="hero-kicker"><SparklesOutline class="ico"/> 创造模式 · 旗舰原创</span>
                  <span v-else class="hero-kicker">{{ heroItem.isVideo ? '今日动态' : '今日精选' }}</span>
                  <h2>{{ heroItem.kind === 'scene' ? heroItem.title : displayTitle(heroItem) }}</h2>
                  <span v-if="heroItem.kind === 'scene'" class="hero-meta">{{ heroItem.intro }}</span>
                  <span v-else class="hero-meta">{{ resLabel(heroItem) }}<template v-if="heroItem.fileMb"> · {{ sizeLabel(heroItem.fileMb) }}</template></span>
                  <div class="hero-actions">
                    <template v-if="heroItem.kind === 'scene'">
                      <button class="btn primary" @click.stop="openDetail(heroItem, $event)"><PlayOutline class="ico"/>进入试玩</button>
                      <button class="btn" @click.stop="applyScene({sceneId:heroItem.sceneId, props:heroItem.sceneProps, monitor:-1})">设为桌面</button>
                    </template>
                    <template v-else>
                      <button class="btn primary" @click.stop="apply(heroItem)">设为壁纸</button>
                      <button class="btn" @click.stop="openDetail(heroItem, $event)">查看详情</button>
                    </template>
                  </div>
                </div>
                <button class="hero-nav prev" title="上一张" @click.stop="heroStep(-1)"><ChevronBackOutline class="ico" /></button>
                <button class="hero-nav next" title="下一张" @click.stop="heroStep(1)"><ChevronForwardOutline class="ico" /></button>
                <div class="hero-foot">
                  <div class="hero-dots" @click.stop>
                    <button
                      v-for="(h, i) in heroPool"
                      :key="h.id"
                      class="hero-dot"
                      :class="{ on: i === (heroIndex % heroPool.length) }"
                      :title="displayTitle(h)"
                      @click="heroIndex = i"
                    ></button>
                  </div>
                  <span class="hero-count">{{ String((heroIndex % heroPool.length) + 1).padStart(2, '0') }} / {{ String(heroPool.length).padStart(2, '0') }}</span>
                </div>
              </div>
            </div>
          </section>
          <!-- 展开精选（分页模式）：位于今日精选下方、壁纸网格上方的精致横向分页微工具条 -->
          <div
            v-if="state.view === 'discover' && !state.loading && listItems.length"
            class="pager-inline-wrap"
            :class="{ 'is-collapsed': heroCollapsed }"
          >
            <div class="pager-inline-clip">
              <nav class="pager-inline-bar" aria-label="壁纸分页">
                <button class="pi-nav-btn" title="上一页（PageUp）" :disabled="state.page <= 1" @click="loadPage(state.page - 1)">
                  <ChevronBackOutline class="ico" /><span>上一页</span>
                </button>
                <div class="pi-nums">
                  <template v-for="(p, idx) in pageItems" :key="idx + '_' + p">
                    <span v-if="p === '...'" class="pi-dots">…</span>
                    <button v-else class="pi-num" :class="{ on: p === state.page }" @click="loadPage(p)">{{ p }}</button>
                  </template>
                </div>
                <label class="pi-jump">
                  <span>跳至</span>
                  <input
                    class="pi-input"
                    type="number"
                    inputmode="numeric"
                    min="1"
                    :max="Math.max(1, state.pages)"
                    :value="state.page"
                    aria-label="跳转到指定页码"
                    @change="onPageInput"
                    @keydown.enter.prevent="$event.target.blur()"
                  />
                </label>
                <button class="pi-nav-btn" title="下一页（PageDown）" :disabled="!canNextPage" @click="loadPage(state.page + 1)">
                  <span>下一页</span><ChevronForwardOutline class="ico" />
                </button>
              </nav>
            </div>
          </div>
          <div v-if="state.loading && state.view === 'discover'" class="grid" :style="gridStyle">
            <div v-for="i in 12" :key="i" class="skeleton" :class="'sk-' + state.kind"></div>
          </div>
          <template v-else>
            <div v-if="state.view === 'discover' && blockedByLogin" class="empty">
              <h3>登录后查看{{ activeSourceLabel }}</h3>
              <p>点击壁纸源旁的登录按钮，扫码或在浏览器中完成授权。</p>
            </div>
            <div v-else-if="state.view === 'discover' && state.pageError && !listItems.length" class="empty feed-error" role="status">
              <h3>{{ activeSourceLabel }} 加载失败</h3>
              <p>{{ state.pageError }}</p>
              <p v-if="activeSourceId === 'wallhaven'">可重试连接，或先浏览无需联网的爬爬原创壁纸。</p>
              <button v-if="activeSourceId === 'wallhaven' && enabledSourceOptions.some(s => s.value === 'builtin:original')"
                class="btn sm" @click="switchActiveSource('builtin:original')">看原创壁纸</button>
              <button class="btn sm" @click="loadPage(pendingPage || 1)">重新加载</button>
            </div>
            <div v-else-if="!listItems.length" class="empty">
              <component :is="state.view === 'favorites' ? HeartOutline : ImageOutline" class="big" />
              <h3>{{ state.view === 'favorites' ? '还没有收藏壁纸' : state.view === 'library' ? '本地库还是空的' : ((['wallhaven','builtin:original'].includes(activeSourceId)) && state.filter === 'video' ? '当前壁纸源仅提供静态壁纸' : '这一页没有匹配的壁纸') }}</h3>
              <p v-if="state.view === 'favorites'">在探索画廊里点卡片右上角的小心心，把喜欢的壁纸收进来。</p>
              <p v-else-if="state.view === 'library'">点右上角「导入本地」，或把视频 / 图片直接拖进窗口。</p>
              <template v-else-if="(['wallhaven','builtin:original'].includes(activeSourceId)) && state.filter === 'video'">
                <p>{{ activeSourceLabel }} 仅收录高清静态图片壁纸，切回「全部」即可浏览。</p>
                <button class="btn primary" style="margin-top: 10px" @click="state.filter = 'all'; loadPage(1)">切换到全部</button>
              </template>
              <p v-else>试试切换分类、筛选条件，或者回到第一页。</p>
            </div>
            <div v-else class="grid" :class="{ 'grid-virtualized': isVirtualized }" :style="gridStyle" ref="gridEl" :key="gridKey">
              <div v-if="vTopPad > 0" class="grid-spacer" :style="{ height: vTopPad + 'px' }" aria-hidden="true"></div>
              <WallpaperCard
                v-for="(it, i) in visibleListItems"
                :key="state.view === 'library' ? libraryKey(it) : it.id"
                :item="it"
                :selecting="selectingLibrary && !it.builtinWallpaper"
                :selected="selectingLibrary && selectedKeys.has(libraryKey(it))"
                :kind="cardKindKey"
                :layout-metrics="gridLayoutMetrics"
                :fav="isFav(it)"
                :active="isActiveItem(it)"
                :applying="applyState.active && applyState.id === it.id"
                :preview-mode="state.settings.previewAuto" :busy="scrollingGrid"
                :auto-play="state.settings.previewAuto === 'auto' && autoPlayIds.includes(it.id)"
                :style="isVirtualized ? undefined : { '--i': i % 12 }"
                @open="openLibraryCard"
                @apply="apply"
                @fav="toggleFav"
                @menu="openCtx"
                @hover="onCardHover"
                @leave="onCardLeave"
              />
              <div v-if="vBottomPad > 0" class="grid-spacer" :style="{ height: vBottomPad + 'px' }" aria-hidden="true"></div>
              <div v-if="isInfinite" ref="sentinelEl" class="grid-sentinel" aria-hidden="true"></div>
            </div>
            <div v-if="(isInfinite || state.scanLimited) && !state.loading && listItems.length" class="infinite-foot">
              <span v-if="state.loadingMore" class="infinite-loader">正在加载更多…</span>
              <button v-else-if="state.scanLimited" class="infinite-retry" @click="continueSearchScan">
                <SearchOutline class="ico" />已扫描前 {{ state.scannedPages }} 页，点此继续搜索更多
              </button>
              <button v-else-if="state.loadMoreError" class="infinite-retry" @click="retryLoadMore">
                <RefreshOutline class="ico" />加载下一页失败，点击重试
              </button>
              <span v-else-if="isInfinite && !state.hasMore" class="infinite-end">已经到底了</span>
            </div>
          </template>
        </div>
        </div>
        <Transition name="fb-pop">
          <button v-if="backTopVisible" class="float-backtop" title="回到顶部" @click="backToTop">
            <ArrowUpOutline class="ico" />
          </button>
        </Transition>
      </template>
    </main>

    <!-- bottom capsule (hidden inside Creator Mode editor/workbench subviews) -->
    <FloatingCapsule
      v-if="!(state.view === 'creator' && creatorSubView !== 'library') && (state.view !== 'discover' || nowPlaying || applyState.active)"
      :item="nowPlaying"
      :status="nowStatus"
      :paused="state.engine.paused"
      :muted="state.settings.muted"
      :auto-muted="state.engine.autoMuted"
      :can-undo="!!previousItem"
      :volume="state.settings.volume || 0"
      :apply="applyState"
      :skin="decorSkin"
      @open="openDetail"
      @toggle="togglePause"
      @next="send({ cmd: 'next' })"
      @mute="toggleMute"
      @disable-automute="disableAutoMute"
      @undo="undoWallpaper"
      @volume="setVolume"
      @topo="openModal('topo')"
      @stop="send({ cmd: 'ctl', op: 'stop' })"
      @discover="setView('discover')"
    />

    <!-- detail modal -->
    <Transition name="modal-pop">
    <div v-if="modal.detail && detailItem" class="modal-mask" @click.self="closeDetail">
      <div class="modal detail-modal" v-bind="layoutDialogBindings('detail')" :class="{ zen: detailZen }" :style="detailOrigin ? { '--ox': detailOrigin.x + 'px', '--oy': detailOrigin.y + 'px' } : {}">
        <button class="modal-close" style="position:absolute;right:12px;top:12px;z-index:8" @click="closeDetail"><CloseOutline class="ico" /></button>
        <div class="dm-left">
          <button class="dm-nav prev" title="上一张（←）" :disabled="!detailHasPrev" @click="detailStep(-1)"><ChevronBackOutline class="ico" /></button>
          <button class="dm-nav next" title="下一张（→）" :disabled="!detailHasNext" @click="detailStep(1)"><ChevronForwardOutline class="ico" /></button>
          <DevicePreviewStage
            :item="detailItem"
            :preview-url="previewSrc(detailItem)"
            :poster-url="thumbSrc(detailItem) || previewSrc(detailItem)"
            :video-url="videoSrc(detailItem)"
            :res-text="resLabel(detailItem)"
            :monitor-text="detailMonitorLabel"
            :filter-style="detailFilter"
            :fit="detailDraft.fit"
            :speed="Number(detailDraft.speed || 1)"
            :video-state="videoState"
            @video-ref="onDetailVideoRef"
            @play-state="onPreviewPlayState"
            @mute-state="onPreviewMuteState"
            @seek="onPreviewSeek"
            @timeupdate="onVideoTime"
            @loadedmetadata="onDetailMeta"
            @image-error="onImageError"
            @image-load="onDetailImageLoad"
            @fullscreen="toggleDetailZen"
            @trim-after-large-video="trimMemory"
          />
        </div>
        <div class="dm-right">
          <div class="dm-head">
            <div class="eyebrow">{{ detailItem.provider === 'local' ? 'LOCAL WALLPAPER' : (detailItem.typeName || activeSourceLabel) }}</div>
            <h2 class="dm-title">{{ displayTitle(detailItem) }}</h2>
            <div class="dm-desc">{{ detailDescription }}</div>
          </div>
          <div class="dm-actions">
            <button class="btn primary" @click="applyFromDetail"><CheckmarkOutline class="ico" />设为壁纸</button>
            <button class="btn" @click="downloadItem(detailItem)"><DownloadOutline class="ico" />保存</button>
            <button class="mini-btn" :class="{ on: isFav(detailItem) }" :title="isFav(detailItem) ? '取消收藏' : '收藏壁纸'" @click="toggleFav(detailItem)">
              <Heart v-if="isFav(detailItem)" class="ico" /><HeartOutline v-else class="ico" />
            </button>
            <button v-if="detailItem.pageUrl" class="mini-btn" title="打开原网页" @click="openUrl(detailItem.pageUrl)"><OpenOutline class="ico" /></button>
            <button class="mini-btn" title="重置实时调参" @click="resetDetailParams"><RefreshOutline class="ico" /></button>
            <button class="mini-btn" :title="detailZen ? '退出无干扰预览' : '无干扰全屏预览'" @click="toggleDetailZen"><ExpandOutline class="ico" /></button>
          </div>
          <div class="dm-tabs">
            <button :class="{ on: detailTab === 'adjust' }" @click="detailTab = 'adjust'">实时调参</button>
            <button :class="{ on: detailTab === 'info' }" @click="detailTab = 'info'">壁纸信息</button>
          </div>
          <div v-if="detailTab === 'adjust'" class="dm-scroll">
            <div class="dm-sync-row">
              <div>
                <b>实时同步到桌面</b>
                <span>{{ detailSyncDesktop ? '当前修改实时联动桌面壁纸' : '仅在预览区生效，不影响正在播放的桌面' }}</span>
              </div>
              <div class="switch" :class="{ on: detailSyncDesktop }" @click="toggleDetailSync"></div>
            </div>
            <div class="field">
              <label>护眼与画质预设</label>
              <div class="preset-pills">
                <button
                  v-for="p in EYE_PRESETS"
                  :key="p.key"
                  class="preset-pill"
                  :class="{ on: detailDraft.eyePreset === p.key }"
                  @click="applyDetailEyePreset(p)"
                >{{ p.label }}</button>
              </div>
            </div>
            <div class="field">
              <label>显示屏幕</label>
              <CustomSelect v-model="detailMonitor" :options="monitorOptions" />
            </div>
            <div class="field">
              <label>铺放模式</label>
              <div class="seg">
                <button :class="{ on: detailDraft.fit === 'cover' }" @click="setDetailFit('cover')">裁切铺满</button>
                <button :class="{ on: detailDraft.fit === 'contain' }" @click="setDetailFit('contain')">适应留边</button>
                <button :class="{ on: detailDraft.fit === 'stretch' }" @click="setDetailFit('stretch')">拉伸铺满</button>
              </div>
            </div>
            <div v-if="detailItem && detailItem.isVideo" class="field">
              <label>播放速度</label>
              <div class="range-row">
                <input type="range" min="0.25" max="4" step="0.05" :value="detailDraft.speed" :style="fillStyle(detailDraft.speed, 0.25, 4)" @input="setDetailSpeed($event.target.value)" />
                <span>{{ Number(detailDraft.speed).toFixed(2) }}×</span>
              </div>
            </div>
            <div class="field">
              <label>亮度</label>
              <div class="range-row">
                <input type="range" min="-100" max="100" step="1" :value="detailDraft.brightness" :style="fillStyle(detailDraft.brightness, -100, 100)" @input="setDetailColor('brightness', $event.target.value)" />
                <span>{{ Math.round(detailDraft.brightness) }}</span>
              </div>
            </div>
            <div class="field">
              <label>对比度</label>
              <div class="range-row">
                <input type="range" min="-100" max="100" step="1" :value="detailDraft.contrast" :style="fillStyle(detailDraft.contrast, -100, 100)" @input="setDetailColor('contrast', $event.target.value)" />
                <span>{{ Math.round(detailDraft.contrast) }}</span>
              </div>
            </div>
            <div class="field">
              <label>饱和度</label>
              <div class="range-row">
                <input type="range" min="-100" max="100" step="1" :value="detailDraft.saturation" :style="fillStyle(detailDraft.saturation, -100, 100)" @input="setDetailColor('saturation', $event.target.value)" />
                <span>{{ Math.round(detailDraft.saturation) }}</span>
              </div>
            </div>
            <div class="field">
              <label>色相</label>
              <div class="range-row">
                <input type="range" min="-180" max="180" step="1" :value="detailDraft.hue" :style="fillStyle(detailDraft.hue, -180, 180)" @input="setDetailColor('hue', $event.target.value)" />
                <span>{{ Math.round(detailDraft.hue) }}°</span>
              </div>
            </div>
            <div class="hint">{{ detailSyncDesktop ? '滑块会实时作用到桌面上的当前壁纸；颜色参数对静态图片和视频都生效。' : '当前为独立预览调参，不会影响正在运行的桌面壁纸；点击「设为壁纸」时一并生效。' }}</div>
          </div>
          <div v-else class="dm-scroll">
            <div v-if="detailColors.length" class="color-bar-box">
              <div style="display:flex;align-items:center;justify-content:space-between">
                <span style="font-size:11.5px;font-weight:700;color:var(--text)">画面色系分析</span>
                <span style="font-size:10.5px;color:var(--dim)">点击色块复制 HEX</span>
              </div>
              <div class="color-bar-track">
                <div
                  v-for="c in detailColors"
                  :key="c.hex"
                  class="color-bar-seg"
                  :style="{ background: c.hex, flex: c.pct }"
                  :title="`${c.name} ${c.hex} (${c.pct}%)`"
                  @click="copyHex(c.hex)"
                ></div>
              </div>
              <div class="color-bar-legend">
                <button v-for="c in detailColors" :key="c.hex" class="color-chip" @click="copyHex(c.hex)">
                  <i :style="{ background: c.hex }"></i>
                  <span>{{ c.name }}</span>
                  <span style="opacity:.68">{{ c.hex }}</span>
                </button>
              </div>
            </div>
            <div class="meta-grid">
              <div class="meta-cell"><div class="k">分辨率</div><div class="v">{{ detailItem.rw ? detailItem.rw + ' × ' + detailItem.rh : '未知' }}</div></div>
              <div class="meta-cell"><div class="k">文件大小</div><div class="v">{{ sizeLabel(detailItem.fileMb) || '未知' }}</div></div>
              <div class="meta-cell"><div class="k">类型</div><div class="v">{{ detailItem.typeName || (detailItem.isVideo ? '动态视频' : '静态图片') }}</div></div>
              <div class="meta-cell"><div class="k">编号</div><div class="v">{{ detailItem.id }}</div></div>
              <div class="meta-cell" style="grid-column:1/-1"><div class="k">本地路径</div><div class="v" :title="detailItem.localPath">{{ detailItem.localPath || '尚未缓存（应用或下载后保存到本机）' }}</div></div>
            </div>
            <div v-if="(detailItem.labels || []).length" class="tags">
              <button v-for="l in detailItem.labels" :key="l" class="tag tag-btn" title="点击按此标签搜索同风格壁纸" @click="searchFromDetailTag(l)"># {{ l }}</button>
            </div>
            <div class="hint">双击任意卡片即可直接应用；再次应用同一张壁纸会复用本地缓存，不再请求网络。</div>
          </div>
        </div>
      </div>
    </div>
    </Transition>

    <!-- topology modal -->
    <Transition name="modal-pop">
    <div v-if="modal.topo" class="modal-mask" @click.self="closeModal('topo')">
      <div class="modal panel-modal" v-bind="layoutDialogBindings('topo')">
        <div class="modal-head">
          <div><h2>多显示器拓扑</h2><div class="sub">每块屏幕都由独立渲染表面承载，可分别设置壁纸</div></div>
          <SkinDecor :skin="decorSkin" place="modal-head" />
          <button class="modal-close" @click="closeModal('topo')"><CloseOutline class="ico" /></button>
        </div>
        <div class="modal-body">
          <div class="topo-stage">
            <div v-for="m in state.monitors" :key="m.index" class="topo-screen" :class="{ on: topoSelected === m.index }" :style="topoScreenStyle(m)" @click="topoSelected = m.index">
              <template v-if="monitorItem(m)">
                <img v-if="thumbSrc(monitorItem(m)) || previewSrc(monitorItem(m))" :src="thumbSrc(monitorItem(m)) || previewSrc(monitorItem(m))" @error="onImageError" />
                <div v-else class="topo-static-fallback">{{ monitorItem(m).isVideo ? '动态视频壁纸' : '高清壁纸' }}</div>
                <span class="topo-shade"></span>
              </template>
              <div class="topo-info">
                <b>{{ m.name }}</b><span>{{ m.w }} × {{ m.h }}</span>
                <span v-if="m.primary" class="primary-dot">主屏</span>
              </div>
            </div>
            <div v-if="!state.monitors.length" class="empty" style="padding:80px 0"><DesktopOutline class="big" /><h3>没有检测到显示器</h3></div>
          </div>
          <div class="topo-legend">
            <span>● 已选：{{ state.monitors.find(m => m.index === topoSelected)?.name || '无' }}</span>
            <span>● 缩放比例按真实桌面坐标还原</span>
            <span>● 当前引擎：独立渲染（每屏一张）</span>
          </div>
          <div style="margin-top: 16px" class="field">
            <label>选择要分配的壁纸</label>
            <div class="topo-pick">
              <div v-for="it in topoPicks" :key="it.id" class="pick" :class="{ on: topoPick && topoPick.id === it.id }" @click="topoPick = it">
                <img v-if="thumbSrc(it)" :src="thumbSrc(it)" @error="onImageError" />
                <video v-else-if="allowInlineVideo(it)" :src="videoSrc(it)" muted preload="metadata"></video>
                <div v-else class="topo-static-fallback">{{ it.isVideo ? '视频' : '壁纸' }}</div>
              </div>
            </div>
          </div>
          <div class="hint" style="margin-top: 10px">选中屏幕后点击「应用到这块屏幕」；也可以应用到全部屏幕同步显示。</div>
        </div>
        <div class="modal-foot">
          <button class="btn" @click="topoPick = nowPlaying; applyTopo()" :disabled="!nowPlaying"><LayersOutline class="ico" />当前壁纸 → 所选屏幕</button>
          <div class="grow"></div>
          <button class="btn" @click="closeModal('topo')">关闭</button>
          <button class="btn primary" :disabled="!topoPick" @click="applyTopo"><CheckmarkOutline class="ico" />应用到这块屏幕</button>
        </div>
      </div>
    </div>
    </Transition>

    <!-- playlist modal -->
    <Transition name="modal-pop">
    <div v-if="modal.playlist" class="modal-mask" @click.self="closeModal('playlist')">
      <div class="modal panel-modal wide" v-bind="layoutDialogBindings('playlist')">
        <div class="modal-head">
          <div><h2>播放列表与自动轮换</h2><div class="sub">按固定间隔自动切换到下一张，支持多套列表</div></div>
          <SkinDecor :skin="decorSkin" place="modal-head" />
          <button class="modal-close" @click="closeModal('playlist')"><CloseOutline class="ico" /></button>
        </div>
        <div class="modal-body">
          <div class="pl-layout">
            <div class="pl-list">
              <button v-for="(p, i) in pl.list" :key="p.id" class="pl-item" :class="{ on: pl.cur === i }" @click="pl.cur = i">
                <AlbumsOutline class="ico" style="width:15px;height:15px" />
                <span style="flex:1;overflow:hidden;text-overflow:ellipsis;white-space:nowrap">{{ p.name }}</span>
                <span class="dot" :class="{ on: p.active && p.enabled }"></span>
              </button>
              <button class="btn sm" style="margin-top: auto" @click="plNew"><AddOutline class="ico" />新建播放列表</button>
            </div>
            <div v-if="curPl" class="pl-detail">
              <div class="row">
                <input v-model="curPl.name" class="text-input" style="flex:1" placeholder="播放列表名称" />
                <button class="btn sm danger" @click="plDelete"><TrashOutline class="ico" /></button>
              </div>
              <div class="row">
                <div class="lbl"><b>启用自动轮换</b><span>每 {{ curPl.interval || 30 }} 秒切换到下一张</span></div>
                <div class="switch" :class="{ on: curPl.enabled }" @click="curPl.enabled = !curPl.enabled"></div>
              </div>
              <div class="row">
                <div class="lbl"><b>轮换间隔（秒）</b><span>最小 5 秒，最大 86400 秒</span></div>
                <input v-model.number="curPl.interval" type="number" min="5" max="86400" class="text-input" style="width: 110px" />
              </div>
              <div class="row">
                <div class="lbl"><b>随机顺序</b><span>轮换时随机挑选下一张，不重复连续播放同一张</span></div>
                <div class="switch" :class="{ on: !!curPl.shuffle }" @click="curPl.shuffle = !curPl.shuffle"></div>
              </div>
              <div class="row">
                <div class="lbl"><b>设为当前活动列表</b><span>同一时间只有一套列表参与轮换</span></div>
                <div class="switch" :class="{ on: curPl.active }" @click="plSetActive"></div>
              </div>
              <div class="pl-add">
                <button class="btn sm" @click="plAddFav"><HeartOutline class="ico" />从收藏添加</button>
                <button class="btn sm" @click="plAddLib"><FolderOpenOutline class="ico" />从本地库添加</button>
                <span class="muted" style="margin-left:auto;font-size:11.5px">{{ curPl.items.length }} 张</span>
              </div>
              <div class="pl-tracks">
                <div v-if="!curPl.items.length" class="muted" style="padding: 28px; text-align: center; font-size: 12.5px">列表还是空的，从收藏或本地库添加壁纸</div>
                <div v-for="(it, idx) in curPl.items" :key="it.id + '_' + idx" class="pl-track" style="cursor:pointer" title="点击立即设为桌面壁纸" @click="apply(it)">
                  <span class="ord">{{ idx + 1 }}</span>
                  <img v-if="thumbSrc(it)" :src="thumbSrc(it)" @error="onImageError" />
                  <video v-else-if="allowInlineVideo(it)" :src="videoSrc(it)" muted preload="metadata"></video>
                  <span class="name">{{ it.title || (it.typeName || '壁纸') }} · {{ resLabel(it) }}</span>
                  <button class="mini-btn" title="上移" @click.stop="plMove(idx, -1)"><ArrowUpOutline class="ico" /></button>
                  <button class="mini-btn" title="下移" @click.stop="plMove(idx, 1)"><ArrowDownOutline class="ico" /></button>
                  <button class="mini-btn" title="移除" @click.stop="plRemove(idx)"><TrashOutline class="ico" /></button>
                </div>
              </div>
            </div>
          </div>
        </div>
        <div class="modal-foot">
          <span class="hint">{{ (curPl && curPl.enabled && !curPl.items.length) ? '请先添加至少 1 张壁纸后再启用自动轮换。' : `启用后，桌面会在 ${curPl?.interval || 30} 秒后开始轮换。` }}</span>
          <div class="grow"></div>
          <button class="btn" @click="closeModal('playlist')">取消</button>
          <button class="btn primary" :disabled="!!(curPl && curPl.enabled && !curPl.items.length)" @click="savePlaylist"><SaveOutline class="ico" />保存并启用</button>
        </div>
      </div>
    </div>
    </Transition>

    <!-- rules modal -->
    <Transition name="modal-pop">
    <div v-if="modal.rules" class="modal-mask" @click.self="closeModal('rules')">
      <div class="modal panel-modal" v-bind="layoutDialogBindings('rules')">
        <div class="modal-head">
          <div><h2>应用性能规则</h2><div class="sub">为指定 exe 单独配置暂停或静音，前台运行时自动生效</div></div>
          <SkinDecor :skin="decorSkin" place="modal-head" />
          <button class="modal-close" @click="closeModal('rules')"><CloseOutline class="ico" /></button>
        </div>
        <div class="modal-body">
          <div class="row" style="align-items: stretch">
            <CustomSelect v-model="rulesNewExe" :options="rulesProcessOptions" style="flex: 1; min-width: 0" placeholder="选择运行中的进程…" />
            <CustomSelect v-model="rulesNewAction" :options="rulesActionOptions" width="140px" />
            <button class="btn primary" @click="rulesAdd"><AddOutline class="ico" />添加规则</button>
          </div>
          <div style="display: flex; flex-direction: column; gap: 7px; margin-top: 14px">
            <div v-for="(r, i) in rulesDraft" :key="r.exe" class="rule-row">
              <div class="exe">{{ r.exe }}<small>当前前台：{{ normalize(state.engine.ruleExe) === normalize(r.exe) ? '正在生效' : '未在前台' }}</small></div>
              <CustomSelect v-model="r.action" :options="rulesActionOptions" width="140px" />
              <button class="mini-btn" title="删除规则" @click="rulesDraft.splice(i, 1)"><TrashOutline class="ico" /></button>
            </div>
            <div v-if="!rulesDraft.length" class="empty" style="padding: 44px 0">
              <OptionsOutline class="big" />
              <h3>还没有应用规则</h3>
              <p>从上方选择一个正在运行的程序，并指定它在前台时的壁纸行为。</p>
            </div>
          </div>
          <div class="hint" style="margin-top: 14px">当前前台：<b>{{ state.engine.ruleExe || '桌面 / 无' }}</b>。全局的「全屏自动暂停」「最大化暂停」「电池暂停」仍会同时生效。</div>
        </div>
        <div class="modal-foot">
          <div class="grow"></div>
          <button class="btn" @click="closeModal('rules')">取消</button>
          <button class="btn primary" @click="saveRules"><SaveOutline class="ico" />保存规则</button>
        </div>
      </div>
    </div>
    </Transition>

    <!-- sources modal (v19 ccwall-source/v1 ecosystem center) -->
    <SourcesModal
      :open="modal.sources"
      :layout-config="layoutDialog('sources')"
      :layout-tokens="layoutTokens"
      :skin="effectiveSkinKey"
      :edition="state.edition"
      :custom-sources="customSources"
      :disabled-sources="state.settings.disabledSources || []"
      :library-count="state.library.length"
      :missing-count="missingLibraryCount"
      :download-dir="state.settings.downloadDir || state.downloadDir || ''"
      :test-result="sourceTestResult"
      :test-results-by-id="sourceTestResultsById"
      :testing-ids="sourceTestingIds"
      :picked-folder="pickedSourceFolder"
      :auth-prompt-source="authPromptSource"
      :auth-prompt-reason="authPromptReason"
      :saved-seq="sourceSavedSeq"
      @close="closeModal('sources')"
      @toggle-builtin="toggleBuiltinSource"
      @save-source="saveCustomSource"
      @import-source="importCustomSource"
      @import-source-url="importCustomSourceUrl"
      @preview-manifest="url => send({ cmd:'source_import_url', url, previewOnly:true })"
      @export-source="exportCustomSource"
      @test-source="testCustomSource"
      @delete-source="deleteCustomSource"
      @open-sources-dir="openSourcesDir"
      @refresh-sources="refreshSources"
      @pick-source-folder="pickSourceFolder"
      @download-url="downloadDirectUrl"
      @pick-folder="pickFolder"
      @open-download-dir="openDownloadDir"
      @clear-cache="clearCache"
      @local-import="localImport"
      @clean-missing="cleanMissingLibrary"
      @go-discover="closeModal('sources'); setView('discover')"
      @save-creds="saveSourceCreds"
      @clear-creds="clearSourceCreds"
      @open-url="openUrl"
      @clear-auth-prompt="authPromptSource = null; authPromptReason = ''"
      @toast="toast"
    />

    <!-- appearance modal -->
    <Transition name="modal-pop" :css="!welcomeOpen">
    <div v-if="modal.appearance || guidePanel === 'theme'" class="modal-mask workshop-mask" @click.self="closeModal('appearance')">
      <div class="modal panel-modal theme-workshop" v-bind="layoutDialogBindings('appearance')">
        <div class="modal-head">
          <div><h2>主题工坊</h2><div class="sub">{{ SKINS.length }} 套内置主题与专属伙伴 · 选择后自动保存</div></div>
          <SkinDecor :skin="decorSkin" place="modal-head" />
          <button class="modal-close" @click="closeModal('appearance')"><CloseOutline class="ico" /></button>
        </div>
        <div class="modal-body theme-workshop-body">
          <div style="display:flex;flex-direction:column;min-width:0">
            <div class="ws-sub-tabs">
              <button :class="{ on: shownWorkshop === 'builtin' }" @click="workshopTab = 'builtin'">内置主题 ({{ SKINS.length }})</button>
              <button :class="{ on: shownWorkshop === 'custom' }" @click="workshopTab = 'custom'">我的主题 ({{ customThemes.length }})</button>
              <button :class="{ on: shownWorkshop === 'layout' }" data-gl-workshop-tab @click="workshopTab = 'layout'">界面布局</button>
            </div>
            <div v-if="shownWorkshop === 'builtin'" class="skin-grid town-grid">
              <button v-for="s in SKINS" :key="s.key" class="skin-card town-card" :data-skin="s.key"
                      :class="{ active: state.settings.skin === s.key }" :aria-pressed="state.settings.skin === s.key"
                      :style="{ '--town-color': s.accent }" :title="s.pet.name + ' · ' + s.pet.bio"
                      @click="updateSetting('skin', s.key)">
                <span class="skin-preview town-scene" aria-hidden="true">
                  <img v-if="s.key === 'shafa'" class="shafa-chair" src="./assets/shafa/chair.jpg" alt="" />
                  <SkinDecor v-else :skin="s.key" place="preview" />
                </span>
                <span class="town-copy">
                  <span class="skin-name">{{ s.name }}<CheckmarkOutline v-if="state.settings.skin === s.key" class="ico" /></span>
                  <span class="skin-tag">{{ s.tag }}</span>
                </span>
                <img class="town-thumb" :src="s.pet.thumb" :alt="s.pet.name" width="70" height="70" draggable="false" decoding="async" />
              </button>
            </div>
            <div v-else-if="shownWorkshop === 'custom'" class="skin-grid">
              <div
                v-for="{ theme: t, name, tag, pet } in workshopThemes"
                :key="t.id"
                class="skin-card custom-skin-card"
                :class="{ active: state.settings.skin === 'custom:' + t.id || state.settings.skin === t.id }"
                @click="updateSetting('skin', 'custom:' + t.id)"
              >
                <span
                  class="skin-preview custom-mini-ui"
                  :style="{
                    '--ct-bg': (resolvedTheme === 'dark' ? t.dark?.bg : t.light?.bg) || t.light?.bg || '#151828',
                    '--ct-panel': (resolvedTheme === 'dark' ? t.dark?.panel : t.light?.panel) || t.light?.panel || '#23273d',
                    '--ct-accent': (resolvedTheme === 'dark' ? t.dark?.accent : t.light?.accent) || t.light?.accent || '#ec4899',
                    '--ct-accent2': (resolvedTheme === 'dark' ? t.dark?.accent2 : t.light?.accent2) || t.light?.accent2 || '#8b5cf6'
                  }"
                >
                  <span class="skin-mini-side"></span>
                  <span class="skin-mini-top"></span>
                  <span class="skin-mini-hero"></span>
                  <i v-for="n in 4" :key="n" class="skin-mini-card"></i>
                  <SkinDecor :skin="pet ? 'flight' : t.baseSkin || 'obsidian'" place="preview" />
                  <img v-if="pet" class="town-flight" :src="pet.thumb" :alt="pet.name" decoding="async" />
                  <img v-else-if="customMascots['custom_' + t.id] || t.mascot?.image" class="skin-custom-avatar" :src="customMascots['custom_' + t.id] || t.mascot.image" alt="" />
                </span>
                <span class="skin-name">{{ name }}<CheckmarkOutline v-if="state.settings.skin === 'custom:' + t.id || state.settings.skin === t.id" class="ico" /></span>
                <span class="skin-tag">{{ tag }}</span>
                <div class="custom-theme-acts" @click.stop>
                  <button class="mini-btn" title="查看代码" aria-label="查看代码" @click="openThemeBuilder('code', t)"><CodeSlashOutline class="ico" /></button>
                  <button class="mini-btn" title="编辑主题" @click="openThemeBuilder('create', t)"><CreateOutline class="ico" /></button>
                  <button class="mini-btn" title="导出 JSON" @click="exportThemeFile({ filename: t.id, content: JSON.stringify(t, null, 2) })"><DownloadOutline class="ico" /></button>
                  <button class="mini-btn" :class="{ 'confirm-del': confirmDelThemeId === t.id }" :title="confirmDelThemeId === t.id ? '再次点击确认删除' : '删除主题'" @click="requestDeleteCustomTheme(t.id)">
                    <span v-if="confirmDelThemeId === t.id">确认？</span>
                    <TrashOutline v-else class="ico" />
                  </button>
                </div>
              </div>
              <div v-if="!customThemes.length" class="empty" style="grid-column:1/-1;padding:34px 12px">
                <ColorPaletteOutline class="big" />
                <h3>还没有自定义主题</h3>
                <p>点击下方「+ 新建主题」可视化定制配色与圆角，或导入社区 .ccwall-theme.json 文件。</p>
              </div>
            </div>
          </div>
          <LayoutWorkshop v-if="shownWorkshop === 'layout'" :selected="layoutSelected" @choose="chooseGalleryLayout"/>
          <div v-if="shownWorkshop !== 'layout'" class="workshop-controls">
            <div class="ws-ctrl-head">
              <b>定制「{{ currentSkinDef.name }}」</b>
              <button v-if="hasActiveSkinOverride || currentMascotSrc" class="btn sm ghost" @click="resetSkinOverride"><RefreshOutline class="ico" />恢复默认</button>
            </div>
            <div class="field">
              <label>明暗模式</label>
              <div class="seg ws-seg-4" data-tour="theme-light">
                <button :class="{ on: state.settings.theme === 'light' }" @click="updateSetting('theme', 'light')">浅色</button>
                <button :class="{ on: state.settings.theme === 'dark' }" @click="updateSetting('theme', 'dark')">深色</button>
                <button :class="{ on: state.settings.theme === 'system' }" @click="updateSetting('theme', 'system')">系统</button>
                <button :class="{ on: state.settings.theme === 'auto_sun' }" title="06:30 浅色 / 18:30 深色" @click="updateSetting('theme', 'auto_sun')">日出日落</button>
              </div>
            </div>
            <div class="field">
              <label>主题强调色 / 副色（全皮肤自由定制）</label>
              <div class="swatches">
                <button v-for="a in ACCENTS" :key="a.value" class="swatch" :class="{ on: activeAccentHex.toLowerCase() === a.value.toLowerCase() }" :style="{ background: `linear-gradient(135deg, ${a.value}, ${a.second})` }" :title="a.name" @click="setSkinOverride('accent', a.value); setSkinOverride('accent2', a.second)"></button>
              </div>
              <div class="ws-color-row">
                <label class="ws-color-chip">
                  <span>主色</span>
                  <input type="color" :value="activeAccentHex" @input="setSkinOverride('accent', $event.target.value)" />
                  <code>{{ activeAccentHex }}</code>
                </label>
                <label class="ws-color-chip">
                  <span>副色</span>
                  <input type="color" :value="activeAccent2Hex" @input="setSkinOverride('accent2', $event.target.value)" />
                  <code>{{ activeAccent2Hex }}</code>
                </label>
              </div>
            </div>
            <div class="field">
              <label>专属小伙伴</label>
              <div v-if="themePet && mascotSource === 'theme'" class="town-profile">
                <img :src="themePet.thumb" alt="" width="52" height="52" draggable="false" decoding="async" />
                <div>
                  <div class="town-name"><strong>{{ currentMascotTitle || themePet.name }}</strong> · {{ themePet.bio }}</div>
                  <div class="town-quote">「{{ currentMascotSpeech || themePet.greeting }}」</div>
                  <ShafaStory v-if="shafaActive" link-only />
                </div>
              </div>
              <div v-else-if="themePet && currentMascotSrc" class="town-custom-note">
                正在使用{{ mascotSource === 'picked' ? '新图' : '原图' }} · 主题伙伴是{{ themePet.name }}
              </div>
              <div class="ws-mascot-bar">
                <button class="btn sm" @click="pickMascot"><ImageOutline class="ico" />更换图片/动图</button>
                <button v-if="currentMascotSrc" class="btn sm ghost" @click="setSkinOverride('mascotFit', currentMascotFit === 'cover' ? 'contain' : 'cover')">{{ currentMascotFit === 'cover' ? '裁切铺满' : '完整适应' }}</button>
                <button v-if="canSwapPet" class="btn sm ghost ms-choice" @click="toggleMascotSource">{{ currentMascotSrc ? '使用主题角色' : '用回原图' }}</button>
                <button v-else-if="currentMascotSrc" class="btn sm ghost" @click="clearMascot">清除图</button>
                <template v-if="themePet && originalMascot && pickedMascot">
                  <button v-if="mascotSource === 'picked'" class="btn sm ghost" @click="setSkinOverride('mascotSource', 'original')">用回原图</button>
                  <button v-else class="btn sm ghost" @click="setSkinOverride('mascotSource', 'picked')">使用新图</button>
                </template>
              </div>
              <div class="ws-mascot-inputs">
                <input class="text-input" :value="activeSkinOverride.title || ''" aria-label="伙伴名字" placeholder="自定义标题（留空用默认）" @input="setSkinOverride('title', $event.target.value)" />
                <input class="text-input" :value="activeSkinOverride.sub || ''" placeholder="自定义副标题（留空自动显示实时状态）" @input="setSkinOverride('sub', $event.target.value)" />
                <input class="text-input" :value="activeSkinOverride.speech || ''" aria-label="点击伙伴时的台词" placeholder="点击角色气泡文字…" @input="setSkinOverride('speech', $event.target.value)" />
              </div>
            </div>
            <div class="field">
              <label>点击特效样式</label>
              <div class="seg ws-seg-4">
                <button v-for="fx in CLICK_FX_STYLES" :key="fx.key" :class="{ on: activeClickFx === fx.key }" @click="setSkinOverride('clickFx', fx.key)">{{ fx.label }}</button>
              </div>
            </div>
            <div class="field town-slider">
              <label>动效与光影强度</label>
              <div class="range-row">
                <input type="range" min="0" max="100" step="5" :value="activeFxIntensity" :style="fillStyle(activeFxIntensity, 0, 100)" @input="setSkinOverride('fxIntensity', Number($event.target.value))" />
                <span>{{ activeFxIntensity }}%</span>
              </div>
            </div>
            <div class="field town-columns">
              <label>卡片列数与预览</label>
              <div class="seg">
                <button v-for="n in [3, 4, 5, 6]" :key="n" :class="{ on: Number(state.settings.columns) === n }" @click="updateSetting('columns', n)">{{ n }} 列</button>
              </div>
            </div>
          </div>
        </div>
        <div v-if="themeUrlModalOpen && shownWorkshop !== 'layout'" class="url-import-bar" style="margin: 0 22px 10px">
          <input v-model="themeUrlModalInput" class="text-input" style="flex:1" placeholder="粘贴 HTTPS 主题 JSON 链接（https://...ccwall-theme.json）" @keydown.enter="submitThemeUrlModal" />
          <button class="btn sm primary" @click="submitThemeUrlModal">立即导入</button>
          <button class="btn sm ghost" @click="themeUrlModalOpen = false">取消</button>
        </div>
        <div class="modal-foot">
          <template v-if="shownWorkshop !== 'layout'">
          <button class="btn sm" data-tour="theme-new" @click="openThemeBuilder('create', null)"><AddOutline class="ico" />新建主题</button>
          <button class="btn sm" @click="importCustomTheme"><DownloadOutline class="ico" />导入主题文件</button>
          <button class="btn sm" @click="themeUrlModalOpen = !themeUrlModalOpen"><LinkOutline class="ico" />链接导入</button>
          <button class="btn sm" @click="openThemeBuilder('spec', null)"><CodeSlashOutline class="ico" />规范 / 模板</button>
          <button class="btn sm ghost" @click="openThemeDir"><OpenOutline class="ico" />主题目录</button>
          <button class="btn sm ghost" title="刷新本地主题目录" @click="refreshThemes"><RefreshOutline class="ico" />刷新</button>
          </template>
          <div class="grow"></div>
          <button class="btn primary" data-tour="theme-finish" @click="closeModal('appearance')"><CheckmarkOutline class="ico" />完成</button>
        </div>
      </div>
    </div>
    </Transition>

    <ThemeBuilderModal
      :open="themeBuilder.open"
      :layout-config="layoutDialog('themeBuilder')"
      :layout-tokens="layoutTokens"
      :skin="effectiveSkinKey"
      :initial-tab="themeBuilder.tab"
      :editing-theme="themeBuilder.editing"
      :picked-mascot="pickedThemeMascot"
      @close="themeBuilder.open = false"
      @save="saveCustomTheme"
      @export="exportThemeFile"
      @import-url="importCustomThemeUrl"
      @pick-mascot="pickThemeMascot"
      @toast="toast"
    />

    <!-- diagnostics -->
    <Transition name="modal-pop">
    <div v-if="modal.diagnostics" class="modal-mask" @click.self="closeModal('diagnostics')">
      <div class="modal panel-modal" v-bind="layoutDialogBindings('diagnostics')">
        <div class="modal-head">
          <div><h2>引擎诊断与挂载</h2><div class="sub">实时查看 WorkerW 层级、硬件解码与各屏幕渲染状态</div></div>
          <SkinDecor :skin="decorSkin" place="modal-head" />
          <button class="modal-close" @click="closeModal('diagnostics')"><CloseOutline class="ico" /></button>
        </div>
        <div class="modal-body" style="display: flex; flex-direction: column; gap: 14px">
          <div v-if="!diag" class="empty" style="padding: 38px 0"><div class="spinner"></div><h3>正在读取引擎状态…</h3></div>
          <template v-else>
            <div class="diag-grid">
              <div class="diag-cell"><div class="k">WorkerW 桌面宿主</div><div class="v">{{ diag.workerw }} · {{ diag.workerClass || '未知' }}</div></div>
              <div class="diag-cell"><div class="k">主进程专用内存</div><div class="v">{{ diag.memory ? `${Number(diag.memory.mainPrivateMb ?? diag.memory.privateMb ?? 0).toFixed(1)} MB（工作集 ${Number(diag.memory.workingSetMb || 0).toFixed(1)} MB）` : '—' }}</div></div>
              <div class="diag-cell"><div class="k">进程树总专用内存</div><div class="v">{{ diag.memory && diag.memory.treePrivateMb != null ? `${Number(diag.memory.treePrivateMb).toFixed(1)} MB（工作集 ${Number(diag.memory.treeWorkingSetMb || 0).toFixed(1)} MB · ${diag.memory.childProcessCount || 0} 子进程）` : '—' }}</div></div>
              <div class="diag-cell"><div class="k">主界面 WebView2</div><div class="v">{{ diag.memory?.mainWebViewStatus || (diag.webviewSleep ? `收进托盘 ${diag.webviewSleepDelay || 10} 秒后释放` : '保持常驻') }}<template v-if="diag.suspendStatus"> · {{ diag.suspendStatus }}</template></div></div>
              <div class="diag-cell"><div class="k">互动场景引擎</div><div class="v">{{ diag.memory?.sceneEngineStatus || diag.sceneStatus || '未启动' }}</div></div>
              <div class="diag-cell"><div class="k">当前暂停原因</div><div class="v">{{ state.engine.pauseReason || diag.pauseReason || '未暂停（正常运行）' }}<template v-if="diag.pauseExe"> · {{ diag.pauseExe }}</template></div></div>
              <div class="diag-cell"><div class="k">显示器 / 渲染表面</div><div class="v">{{ diag.monitorCount }} 屏 · {{ diag.slotCount }} 个表面</div></div>
              <div class="diag-cell"><div class="k">后台休眠策略</div><div class="v">{{ diag.webviewSleep ? `收进托盘 ${diag.webviewSleepDelay || 10}s 释放（普通最小化常驻）` : '主界面常驻' }} · {{ diag.sceneDeepSleep ? `场景暂停 ${diag.sceneDeepSleepDelay || 30}s 静帧休眠` : '场景常驻' }}</div></div>
            </div>
            <div class="diag-table">
              <div class="diag-tr head"><span>屏幕</span><span>解码 / 帧率</span><span>硬解 / 阶段</span><span>状态</span></div>
              <div v-for="s in (diag.slots || [])" :key="s.monitor" class="diag-tr">
                <span>#{{ s.monitor + 1 }}</span>
                <span>{{ s.videoCodec || '—' }} · <template v-if="s.mode === 'scene'">{{ s.scenePhase === '活跃运行' ? (s.fpsSampleAgeMs >= 0 && s.fpsSampleAgeMs <= 6000 ? `实测 ${(s.actualFps || 0).toFixed(1)} / 目标 ${s.targetFps || 30} fps` : `目标 ${s.targetFps || 30} fps · 采样中`) : `${s.scenePhase || '已暂停'} (0.0 fps)` }}</template><template v-else>{{ (s.fps || 0).toFixed(1) }} fps</template><template v-if="s.fileBytes"> · {{ sizeLabel((s.fileBytes / 1048576).toFixed(1)) }}</template></span>
                <span>{{ s.hwdec || '—' }}</span>
                <span :class="s.attached ? 'ok' : 'bad'">{{ s.attached ? '已挂载' : '未挂载' }}</span>
              </div>
              <div v-if="!(diag.slots || []).length" class="diag-tr"><span>—</span><span>暂无渲染表面</span><span>—</span><span class="bad">未挂载</span></div>
            </div>
            <div class="meta-grid">
              <div class="meta-cell" style="grid-column:1/-1"><div class="k">数据目录</div><div class="v" :title="state.appDir">{{ state.appDir }}</div></div>
            </div>
            <div class="hint">如果壁纸层被系统更新、explorer 重启或第三方桌面工具遮挡，点击「一键重新挂载」会重建渲染表面并恢复上次壁纸。</div>
          </template>
        </div>
        <div class="modal-foot">
          <button class="btn" @click="openDiagnostics"><RefreshOutline class="ico" />刷新状态</button>
          <button class="btn" @click="trimMemory"><TrashOutline class="ico" />一键释放空闲内存</button>
          <div class="grow"></div>
          <button class="btn" @click="closeModal('diagnostics')">关闭</button>
          <button class="btn primary" @click="remount"><ScanOutline class="ico" />一键重新挂载</button>
        </div>
      </div>
    </div>
    </Transition>

    <!-- spotlight -->
    <Transition name="modal-pop">
    <div v-if="modal.spotlight" class="modal-mask spot-mask" @click.self="closeModal('spotlight')">
      <div class="spot">
        <div class="spot-search">
          <SearchOutline class="ico" />
          <input ref="spotInput" v-model="spotQ" placeholder="快速选择收藏或本地壁纸…" @keydown.esc="closeModal('spotlight')" />
          <span class="tag">Esc 关闭</span>
        </div>
        <div class="spot-list">
          <div v-if="!spotItems.length" class="empty" style="padding: 34px 0"><SparklesOutline class="big" /><h3>没有匹配的壁纸</h3><p>先收藏几张壁纸，Alt + W 就能随时唤出它们。</p></div>
          <div v-for="(it, i) in spotItems" :key="it.id" class="spot-row" :class="{ on: i === spotIndex }" @mouseenter="spotIndex = i" @click="apply(it); closeModal('spotlight')">
            <img v-if="thumbSrc(it)" :src="thumbSrc(it)" @error="onImageError" />
            <video v-else-if="allowInlineVideo(it)" :src="videoSrc(it)" muted preload="metadata"></video>
            <div v-else class="topo-static-fallback" style="width:52px;height:34px;border-radius:6px;font-size:10px">{{ it.isVideo ? '视频' : '壁纸' }}</div>
            <div class="sm"><b>{{ displayTitle(it) }} · {{ resLabel(it) }}</b><span>{{ it.typeName || (it.provider === 'local' ? '本地壁纸' : activeSourceLabel) }}{{ it.isVideo ? ' · 动态视频' : '' }}</span></div>
            <span class="k">↵ 应用</span>
          </div>
        </div>
        <div class="spot-foot"><span><kbd>↑</kbd><kbd>↓</kbd> 选择</span><span><kbd>Enter</kbd> 设为壁纸</span><span><kbd>Esc</kbd> 关闭</span><span style="margin-left:auto">收藏 {{ state.favorites.length }} · 本地 {{ state.library.length }}</span></div>
      </div>
    </div>
    </Transition>

    <ContextMenu
      :open="ctx.open"
      :x="ctx.x"
      :y="ctx.y"
      :items="ctxItems"
      :layout-tokens="layoutV2 ? layoutTokens : null"
      :layout-mode="layoutActive ? layoutViewDoc.layout.menu.mode : ''"
      :layout-align="layoutActive ? layoutViewDoc.layout.menu.align : ''"
      @close="ctx.open = false"
      @select="onCtxSelect"
    />
    <Transition name="drop-fade">
      <div v-if="dragActive" class="drop-overlay">
        <div class="drop-card">
          <div class="drop-ico"><AddOutline /></div>
          <b>松开鼠标，导入壁纸 / 互动场景</b>
          <span>支持图片、视频、文件夹与 .html 互动壁纸，导入后自动分类入库</span>
        </div>
      </div>
    </Transition>

    <!-- non-forced online update modal -->
    <Transition name="modal-pop">
    <div v-if="updateVisible" class="modal-mask update-mask" style="z-index: 160" @click.self="!updateState.downloading && !updateState.verified && closeUpdate()">
      <div class="modal update-modal" role="dialog" aria-modal="true" aria-labelledby="update-heading">
        <div class="modal-head">
          <div>
            <h2 id="update-heading">{{ updateState.verified ? '安装包已就绪' : '发现新版本' }} · v{{ updateState.latestVersion }}</h2>
            <div class="sub">{{ updateState.title || (releaseChannel === 'beta' ? '爬爬壁纸公测版更新' : releaseChannel === 'dev' ? '爬爬壁纸内测版更新' : '爬爬壁纸正式版更新') }}<template v-if="updateState.releaseDate"> · {{ updateState.releaseDate }}</template></div>
          </div>
          <SkinDecor :skin="decorSkin" place="modal-head" />
          <button class="modal-close" :disabled="updateState.installing" :aria-label="updateState.downloading ? '取消下载并关闭' : '关闭更新窗口'" :title="updateState.downloading ? '取消下载并关闭' : '关闭'" @click="closeUpdate"><CloseOutline class="ico" /></button>
        </div>
        <div class="modal-body update-body">
          <div class="upd-ver-row">
            <span class="upd-badge old">v{{ state.version }}</span>
            <span class="upd-arrow">→</span>
            <span class="upd-badge new">v{{ updateState.latestVersion }}</span>
            <span v-if="updateState.fileSize" class="upd-size">安装包体积 {{ updateState.fileSize }}</span>
          </div>
          <ul v-if="updateState.notes.length" class="upd-notes">
            <li v-for="(n, idx) in updateState.notes" :key="idx">{{ n }}</li>
          </ul>
          <div v-if="updateState.downloading" class="upd-prog-wrap">
            <div class="upd-prog-head">
              <span>{{ updateState.verifying ? '正在校验安装包' : updateState.lanes > 1 ? 'CDN · ' + updateState.lanes + ' 路分段' : updateState.lanes ? '单路下载' : '正在连接' }} · {{ (updateState.received / 1048576).toFixed(1) }} MB<span v-if="updateState.bytesPerSecond"> · {{ updateState.bytesPerSecond >= 1048576 ? (updateState.bytesPerSecond / 1048576).toFixed(1) + ' MB/s' : Math.round(updateState.bytesPerSecond / 1024) + ' KB/s' }}</span></span>
              <b>{{ updateState.percent }}%</b>
            </div>
            <div class="upd-prog-track"><div class="upd-prog-bar" :style="{ width: updateState.percent + '%' }"></div></div>
          </div>
          <div v-if="updateState.error" class="upd-err" role="alert">{{ updateState.error }}</div>
          <p v-else-if="updateState.verified" class="upd-hint" role="status">已通过 SHA-256 校验。点击「立即安装」才会启动安装程序，关闭窗口会清除安装包。</p>
          <p v-else-if="updateState.cancelled" class="upd-hint" role="status">下载已取消。可以重新下载，也可以前往官网下载。</p>
          <p v-else-if="updateState.downloading && downloadPage" class="upd-hint">下载慢？点「去官网下载」会停止这里的下载，打开浏览器。</p>
        </div>
        <div class="modal-foot upd-actions">
          <button v-if="!updateState.downloading && !updateState.verified && !updateState.cancelled && !updateState.error" class="btn ghost" @click="skipUpdateVersion">跳过此版本</button>
          <button v-if="downloadPage && !updateState.verified" class="btn ghost upd-web" @click="downloadOnWebsite">去官网下载</button>
          <div class="grow"></div>
          <button v-if="updateState.downloading" class="btn" @click="cancelDownload">取消下载</button>
          <template v-else-if="updateState.verified">
            <button class="btn" :disabled="updateState.installing" @click="closeUpdate">关闭并清除</button>
            <button class="btn primary" :disabled="updateState.installing" @click="installUpdate">{{ updateState.installing ? '正在启动…' : '立即安装' }}</button>
          </template>
          <template v-else>
            <button class="btn" @click="closeUpdate" title="同一版本不会再自动提醒，可在设置中手动检查">暂不更新</button>
            <button class="btn primary" @click="startDownloadUpdate">
              <DownloadOutline class="ico" />{{ updateState.cancelled || updateState.error ? '重新下载' : '下载更新' }}
            </button>
          </template>
        </div>
      </div>
    </div>
    </Transition>

    <!-- centered grouped settings modal (760px golden ratio, strictly viewport-centered) -->
    <Teleport to="body">
    <Transition name="modal-pop" :css="!welcomeOpen">
    <div v-if="welcomeOpen ? guideStep?.tab : modal.settings" class="modal-mask settings-mask" @click.self="closeModal('settings')">
      <div class="modal settings-modal" v-bind="layoutDialogBindings('settings')">
        <div class="modal-head preference-head">
          <div class="preference-title"><SettingsOutline aria-hidden="true"/><h2>偏好设置</h2></div>
          <span class="save-hint" title="设置修改后自动保存，并与系统托盘同步"><CheckmarkOutline/>自动保存</span>
          <button class="modal-close" @click="closeModal('settings')"><CloseOutline class="ico" /></button>
        </div>
        <div class="set-modal-body">
          <nav class="set-nav" aria-label="设置分类">
            <button data-tour="tab-appearance" :class="{ on: shownTab === 'appearance' }" @click="settingsTab = 'appearance'">
              <ColorPaletteOutline class="ico" /><span>外观与体验</span>
            </button>
            <button data-tour="tab-playback" :class="{ on: shownTab === 'playback' }" @click="settingsTab = 'playback'">
              <SpeedometerOutline class="ico" /><span>播放与节能</span>
            </button>
            <button data-tour="tab-interactive" :class="{ on: shownTab === 'interactive' }" @click="settingsTab = 'interactive'">
              <SparklesOutline class="ico" /><span>互动与天气</span>
            </button>
            <button data-tour="tab-system" :class="{ on: shownTab === 'system' }" @click="settingsTab = 'system'">
              <SettingsOutline class="ico" /><span>存储与系统</span>
            </button>
            <button data-tour="tab-about" :class="{ on: shownTab === 'about' }" @click="settingsTab = 'about'">
              <InformationCircleOutline class="ico" /><span>关于与更新</span>
            </button>
            <div v-if="themePet?.src" class="preference-pet" aria-hidden="true">
              <Paw/><Paw/><Paw/>
              <img :src="themePet.src" alt="" draggable="false">
            </div>
          </nav>

          <div class="set-pane">
            <!-- 1. 外观与体验 -->
            <template v-if="shownTab === 'appearance'">
              <section class="set-group">
                <div class="set-group-head"><ColorPaletteOutline class="ico" />主题皮肤与明暗</div>
                <div class="row">
                  <div class="lbl"><b>主题皮肤</b><span>当前：{{ currentSkinDef.name }} · {{ currentSkinDef.tag }}</span></div>
                  <button class="btn sm primary" @click="closeModal('settings'); openModal('appearance')"><ColorPaletteOutline class="ico" />打开主题工坊</button>
                </div>
                <div class="row">
                  <div class="lbl"><b>明暗模式</b><span>支持日出日落自动切换（06:30 浅色 / 18:30 深色）</span></div>
                  <div class="seg">
                    <button :class="{ on: state.settings.theme === 'light' }" @click="updateSetting('theme', 'light')">浅色</button>
                    <button :class="{ on: state.settings.theme === 'dark' }" @click="updateSetting('theme', 'dark')">深色</button>
                    <button :class="{ on: state.settings.theme === 'system' }" @click="updateSetting('theme', 'system')">跟随系统</button>
                    <button :class="{ on: state.settings.theme === 'auto_sun' }" @click="updateSetting('theme', 'auto_sun')">日出日落</button>
                  </div>
                </div>
                <div class="row">
                  <div class="lbl"><b>强调色</b><span>当前皮肤可随时在主题工坊中自由覆写强调色与副色</span></div>
                  <div class="swatches">
                    <button v-for="a in ACCENTS" :key="a.value" class="swatch" :class="{ on: activeAccentHex.toLowerCase() === a.value.toLowerCase() }" :style="{ background: `linear-gradient(135deg, ${a.value}, ${a.second})` }" :title="a.name" @click="setSkinOverride('accent', a.value); setSkinOverride('accent2', a.second)"></button>
                  </div>
                </div>
                <div class="row">
                  <div class="lbl"><b>卡片列数</b><span>画廊每行显示的壁纸数量</span></div>
                  <div class="seg">
                    <button v-for="n in [3, 4, 5, 6]" :key="n" :class="{ on: Number(state.settings.columns) === n }" @click="updateSetting('columns', n)">{{ n }} 列</button>
                  </div>
                </div>
                <div class="row">
                  <div class="lbl"><b>卡片预览</b><span>悬停 200ms 后淡入静音视频 / 高清图</span></div>
                  <div class="seg">
                    <button :class="{ on: state.settings.previewAuto === 'hover' }" @click="updateSetting('previewAuto', 'hover')">悬停</button>
                    <button :class="{ on: state.settings.previewAuto === 'auto' }" @click="updateSetting('previewAuto', 'auto')">视口自动</button>
                  </div>
                </div>
                <div class="row">
                  <div class="lbl"><b>特效强度</b><span>统一控制光影、视差、漂浮装饰与动效（0% 完全关闭）</span></div>
                  <div class="range-row" style="width: 176px">
                    <input type="range" min="0" max="100" step="5" :value="activeFxIntensity" :style="fillStyle(activeFxIntensity, 0, 100)" @input="setSkinOverride('fxIntensity', Number($event.target.value))" />
                    <span>{{ activeFxIntensity }}%</span>
                  </div>
                </div>
              </section>
            </template>

            <!-- 2. 播放与节能 -->
            <template v-else-if="shownTab === 'playback'">
              <section class="set-group">
                <div class="set-group-head"><SpeedometerOutline class="ico" />智能节能与播放策略</div>
                <div class="row">
                  <div class="lbl"><b>全屏节能暂停</b><span>全屏应用 / 游戏前台时自动暂停视频壁纸（截屏工具绝不误暂停）</span></div>
                  <div class="switch" :class="{ on: state.settings.energySave }" @click="ctl('energy', !state.settings.energySave)"></div>
                </div>
                <div class="row">
                  <div class="lbl"><b>最大化时暂停</b><span>前台窗口最大化时自动暂停</span></div>
                  <div class="switch" :class="{ on: state.settings.maximizedPause }" @click="ctl('maxpause', !state.settings.maximizedPause)"></div>
                </div>
                <div class="row">
                  <div class="lbl"><b>多窗口遮挡时暂停</b><span>每屏独立判断，持续遮挡至少 95% 时暂停，露出 10% 后恢复</span></div>
                  <button type="button" class="switch" role="switch" aria-label="多窗口遮挡时暂停" :aria-checked="!!state.settings.smartCover" :class="{ on: state.settings.smartCover }" @click="ctl('smartcover', !state.settings.smartCover)"></button>
                </div>
                <div class="row">
                  <div class="lbl"><b>使用电池时暂停</b><span>拔掉电源后自动节省笔记本电量</span></div>
                  <div class="switch" :class="{ on: state.settings.batteryPause }" @click="ctl('battery', !state.settings.batteryPause)"></div>
                </div>
                <div class="row">
                  <div class="lbl"><b>其他音频自动静音</b><span>检测到音乐、视频或通话声音时静音壁纸，结束后 1.5 秒恢复</span></div>
                  <div class="switch" :class="{ on: state.settings.autoMuteOther !== false }" @click="ctl('automute', state.settings.autoMuteOther === false)"></div>
                </div>
                <div class="row">
                  <div class="lbl"><b>铺放模式</b><span>裁切铺满 / 适应留边 / 拉伸铺满</span></div>
                  <div class="seg">
                    <button :class="{ on: state.settings.fit === 'cover' }" @click="setFit('cover')">填充</button>
                    <button :class="{ on: state.settings.fit === 'contain' }" @click="setFit('contain')">适应</button>
                    <button :class="{ on: state.settings.fit === 'stretch' }" @click="setFit('stretch')">拉伸</button>
                  </div>
                </div>
                <div class="row">
                  <div class="lbl"><b>壁纸音量</b><span>调节动态与互动壁纸的播放音量</span></div>
                  <div style="display:flex;align-items:center;gap:8px">
                    <input type="range" min="0" max="100" step="1" style="width: 140px" :value="state.settings.volume"
                           :style="fillStyle(state.settings.volume, 0, 100)" @input="setVolume($event.target.value)" />
                    <span class="set-vol-val">{{ state.settings.muted ? '静音' : Math.round(state.settings.volume) + '%' }}</span>
                    <button class="mini-btn" :class="{ on: !state.settings.muted }" @click="toggleMute">
                      <VolumeHighOutline v-if="!state.settings.muted" class="ico" /><VolumeMuteOutline v-else class="ico" />
                    </button>
                  </div>
                </div>
                <div class="row">
                  <div class="lbl"><b>应用规则</b><span>为指定 exe 单独配置暂停或静音</span></div>
                  <button class="btn sm" @click="closeModal('settings'); openModal('rules')">管理规则 <ChevronForwardOutline class="ico" /></button>
                </div>
                <div class="row">
                  <div class="lbl"><b>推荐配置</b><span>一键恢复节能模式、其他音频静音、后台释放 WebView</span></div>
                  <button class="btn sm" @click="resetRecommended">恢复推荐</button>
                </div>
              </section>
            </template>

            <!-- 3. 互动壁纸与天气 -->
            <template v-else-if="shownTab === 'interactive'">
              <section class="set-group">
                <div class="set-group-head"><SparklesOutline class="ico" />互动壁纸引擎与天气同步</div>
                <div class="row">
                  <div class="lbl"><b>互动壁纸性能档位</b><span>30fps 省电流畅可使 GPU 与显存占用直降一半</span></div>
                  <div class="seg">
                    <button :class="{ on: Number(state.settings.sceneFps || 30) <= 30 }" @click="setSceneFps(30)">30fps 省电</button>
                    <button :class="{ on: Number(state.settings.sceneFps || 30) > 30 }" @click="setSceneFps(60)">60fps 丝滑</button>
                  </div>
                </div>
                <div class="row">
                  <div class="lbl"><b>桌面鼠标点击穿透</b><span>仅在桌面空白处响应互动壁纸点击与悬停，绝不干扰前台应用</span></div>
                  <div class="switch" :class="{ on: state.settings.sceneInteractive !== false }" @click="updateSetting('sceneInteractive', state.settings.sceneInteractive === false)"></div>
                </div>
              </section>
            </template>

            <!-- 4. 存储与系统 -->
            <template v-else-if="shownTab === 'system'">
              <section class="set-group">
                <div class="set-group-head"><FolderOpenOutline class="ico" />存储路径与缓存</div>
                <div class="row">
                  <div class="lbl set-path-lbl"><b>下载目录</b><span class="set-wrap-path">{{ state.settings.downloadDir || state.downloadDir || '未设置' }}</span></div>
                  <div style="display:flex;gap:6px;flex-shrink:0">
                    <button class="btn sm" @click="pickFolder"><FolderOutline class="ico" />更改</button>
                    <button class="btn sm" @click="openDownloadDir"><OpenOutline class="ico" />打开</button>
                  </div>
                </div>
                <div class="row">
                  <div class="lbl set-path-lbl">
                    <b>壁纸缓存</b><span class="set-wrap-path">{{ cacheDir }}</span>
                    <span>更改后只影响新缓存，旧文件保留在原处，清理时一起统计。</span>
                    <button v-if="cacheDir !== defaultCacheDir" class="cache-reset" @click="send({ cmd: 'reset_cache_folder' })">恢复默认位置</button>
                  </div>
                  <div class="cache-buttons">
                    <button class="btn sm" @click="send({ cmd: 'pick_cache_folder' })"><FolderOutline class="ico" />更改</button>
                    <button class="btn sm" @click="send({ cmd: 'open_folder', path: cacheDir })"><OpenOutline class="ico" />打开</button>
                    <button class="btn sm danger" @click="clearCache"><TrashOutline class="ico" />清理缓存</button>
                  </div>
                </div>
                <div class="row">
                  <div class="lbl"><b>本地壁纸库</b><span>共 {{ state.library.length }} 张壁纸</span></div>
                  <button class="btn sm" style="flex-shrink:0" @click="localImport"><AddOutline class="ico" />导入本地</button>
                </div>
              </section>

              <section class="set-group">
                <div class="set-group-head"><SettingsOutline class="ico" />系统集成与快捷键</div>
                <div class="row">
                  <div class="lbl"><b>新手引导</b><span>跟着高亮提示了解各项功能，最后可调整桌面偏好。</span></div>
                  <button class="btn sm" @click="welcomeOpen = true">再看一次</button>
                </div>
                <div class="row">
                  <div class="lbl"><b>隐藏桌面图标</b><span>{{ desktopIcons === null ? '暂时读不到 Windows 桌面状态' : '开启后隐藏桌面上的所有图标，关闭即可恢复。文件仍在原处。' }}</span></div>
                  <button v-if="desktopIcons === null" class="btn sm" @click="readIcons">重新读取</button>
                  <button v-else class="switch desktop-switch" role="switch" aria-label="隐藏桌面图标" :aria-checked="!desktopIcons"
                    :class="{ on: !desktopIcons }" @click="send({ cmd: 'desktop_icons', visible: !desktopIcons })"></button>
                </div>
                <div class="row">
                  <div class="lbl"><b>静态壁纸同步写入 Windows 个性化背景</b><span>默认关闭，静态壁纸由原生低占窗口渲染，不覆盖系统锁屏</span></div>
                  <div class="switch" :class="{ on: !!state.settings.staticBackground }" @click="updateSetting('staticBackground', !state.settings.staticBackground)"></div>
                </div>
                <div class="row">
                  <div class="lbl"><b>开机自动启动</b><span>静默后台启动并恢复上次桌面壁纸</span></div>
                  <div class="switch" :class="{ on: state.settings.autostart }" @click="setAutostart(!state.settings.autostart)"></div>
                </div>
                <div v-if="state.settings.autostart" class="row">
                  <div class="lbl"><b>登录后延迟 8 秒启动</b><span>避开开机高负载时段</span></div>
                  <div class="switch" :class="{ on: state.settings.autostartDelay }" @click="updateSetting('autostartDelay', !state.settings.autostartDelay)"></div>
                </div>
                <div class="row">
                  <div class="lbl"><b>托盘休眠释放 WebView 内存</b><span>仅关闭到系统托盘后释放主界面进程；普通最小化保留实例实现秒级恢复</span></div>
                  <div class="switch" :class="{ on: state.settings.webviewSleep }" @click="updateSetting('webviewSleep', !state.settings.webviewSleep)"></div>
                </div>
                <div v-if="state.settings.webviewSleep" class="row">
                  <div class="lbl"><b>WebView 休眠延迟</b><span>推荐 10 秒，静态壁纸后台常驻仅占几十 MB</span></div>
                  <div class="seg">
                    <button v-for="sec in [5, 10, 20, 30]" :key="sec" :class="{ on: Number(state.settings.webviewSleepDelay ?? 10) === sec }" @click="updateSetting('webviewSleepDelay', sec)">{{ sec }} 秒</button>
                  </div>
                </div>
                <div class="row">
                  <div class="lbl"><b>关闭窗口时最小化到托盘</b><span>后台继续运行壁纸；托盘右键可完全退出</span></div>
                  <div class="switch" :class="{ on: state.settings.closeToTray }" @click="updateSetting('closeToTray', !state.settings.closeToTray)"></div>
                </div>
                <div class="row">
                  <div class="lbl"><b>进程优先级</b><span>默认正常，按需可实时调用 SetPriorityClass</span></div>
                  <CustomSelect
                    :model-value="state.settings.priority"
                    :options="priorityOptions"
                    width="150px"
                    @update:model-value="updateSetting('priority', $event)"
                  />
                </div>
                <div class="row">
                  <div class="lbl"><b>全局快捷键</b><span>任意界面快速控制壁纸</span></div>
                  <div style="display:flex;gap:6px;flex-wrap:wrap;justify-content:flex-end">
                    <span class="tag" title="唤出速选弹窗">Alt + W 速选</span>
                    <span class="tag" title="暂停 / 继续壁纸">Alt + P 暂停</span>
                    <span class="tag" title="静音 / 取消静音">Alt + M 静音</span>
                  </div>
                </div>
                <div class="row">
                  <div class="lbl"><b>完全退出软件</b><span>停止壁纸引擎并退出后台进程</span></div>
                  <button class="btn sm danger" @click="win('quit')"><CloseOutline class="ico" />完全退出</button>
                </div>
              </section>
            </template>

            <!-- 5. 关于与更新 -->
            <template v-else>
              <AboutPanel
                :app-name="state.appName" :icon="appIcon"
                :official="state.officialBuild" :store="state.storeBuild" :version="state.version" :build="state.buildInfo"
                :usage="state.settings.usageOptIn === true" @usage="setUsage"
                :origin="officialOrigin" :channel="releaseChannel" :update="updateState"
                :portal="portal" :auto="state.settings.autoCheckUpdate !== false"
                @open="openUrl" @refresh="!welcomeOpen && syncPortal($event)" @check="checkUpdateManual" @notes="openWhatsNewPreview"
                @copy="copyVersionInfo" @auto="updateSetting('autoCheckUpdate', $event)" />
            </template>
          </div>
        </div>
      </div>
    </div>
    </Transition>

    <!-- 仅由关于页打开本版更新日志 -->
    <Transition name="modal-pop">
    <div v-if="modal.whatsNew" class="modal-mask" @click.self="dismissWhatsNew">
      <div class="modal whatsnew-modal">
        <div class="modal-head">
          <div class="wn-head-left">
            <img class="wn-head-ico" :src="appIcon" :alt="state.appName" draggable="false" />
            <div>
              <div class="wn-kicker-row">
                <span class="wn-ver-badge">本版日志 · v{{ state.version }}</span>
                <span v-if="state.buildInfo.commit" class="wn-meta-pill">{{ state.buildInfo.commit }}</span>
                <span v-if="state.buildInfo.buildTime" class="wn-meta-pill">{{ state.buildInfo.buildTime }}</span>
              </div>
              <h2>{{ state.buildInfo.title || `${state.appName} v${state.version} 更新内容` }}</h2>
            </div>
          </div>
          <SkinDecor :skin="decorSkin" place="modal-head" />
          <button class="modal-close" @click="dismissWhatsNew"><CloseOutline class="ico" /></button>
        </div>
        <div class="modal-body wn-body">
          <p v-if="state.buildInfo.summary" class="wn-summary">{{ state.buildInfo.summary }}</p>
          <ol class="wn-list">
            <li v-for="(note, idx) in state.buildInfo.notes" :key="'wn-' + idx">
              <span class="wn-idx">{{ idx + 1 }}</span>
              <span class="wn-txt">{{ note }}</span>
            </li>
          </ol>
        </div>
        <div class="modal-foot">
          <button class="btn ghost" @click="openAboutFromWhatsNew"><InformationCircleOutline class="ico" />在关于页查看</button>
          <div class="grow"></div>
          <button class="btn primary" @click="dismissWhatsNew"><CheckmarkOutline class="ico" />关闭日志</button>
        </div>
      </div>
    </div>
    </Transition>
    </Teleport>

    <!-- Read-only instances keep the real gallery, open drafts and tools untouched. -->
    <SourcesModal v-if="guidePanel === 'sources'" open :skin="effectiveSkinKey" :edition="state.edition"
      :layout-config="layoutDialog('sources')" :layout-tokens="layoutTokens"
      :disabled-sources="state.settings.disabledSources || []" :library-count="state.library.length" />
    <div v-if="guidePanel === 'studio'" class="modal-mask" inert>
      <div class="tour-studio">
        <CreatorStudio :scenes="scenesList" :active-scene-id="activeSceneId"
          :scene-interactive="state.settings.sceneInteractive !== false" :scene-fps="Number(state.settings.sceneFps || 30)"
          :layout-config="layoutCreatorConfig" :layout-tokens="layoutTokens" />
      </div>
    </div>
    <FirstRun v-if="welcomeOpen" :preferences="state.settings" :icons="desktopIcons"
      :view="state.view" :search="showTopSearch" :playing="!!nowPlaying" :online="!!releaseChannel"
      @step="guideStep = $event" @finish="finishWelcome" @refresh="readIcons" />
    <FirstUsage v-else-if="needsUsageChoice" @choose="setUsage"/>
    <StoragePrompt v-if="storagePrompt" :key="storagePrompt.type" :request="storagePrompt"
      @dismiss="storagePrompt = null" @confirm="confirmStorage" />
    <!-- toasts -->
    <div class="toasts">
      <div v-for="t in toasts" :key="t.id" class="toast" :class="t.level"><span class="dot"></span>{{ t.msg }}</div>
    </div>
  </div>
</template>

<style scoped>
.tour-studio{width:calc(100% - 28px);height:calc(100% - 28px);overflow:hidden;border-radius:20px;background:var(--bg);color:var(--text)}
.desktop-switch{border:0;padding:0}
.library-batch,.cache-buttons{display:flex;gap:6px;align-items:center;flex-wrap:wrap}
.library-batch{font-size:13px;color:var(--sub)}
.library-batch span{font-weight:600;margin-right:4px;color:var(--text)}
.library-batch button:disabled{opacity:.46;cursor:default}
.cache-buttons{justify-content:flex-end;max-width:48%;flex-shrink:0}
.cache-reset{background:none;color:var(--accent);border:0;padding:0;cursor:pointer;font-size:12px;margin-top:4px;width:fit-content}
.source-filter-bar.library-actions{flex-wrap:wrap;justify-content:space-between}
.library-actions .cat-scroll-track{display:none}
.library-actions .seg{margin-left:auto}
.papa-credits { font-size:13px; line-height:1.65; overflow-wrap:anywhere }
.papa-credits .papa-credit-title { font-size:15px; font-weight:650 }
.papa-credits details { margin-top:12px }
.papa-credits summary { cursor:pointer; font-weight:600 }
.papa-credits p { margin:6px 0 10px }
</style>
