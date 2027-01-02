<script setup>
import { computed, nextTick, onBeforeUnmount, onMounted, ref, watch } from 'vue'
import {
  DesktopOutline, LaptopOutline, TabletPortraitOutline, PhoneLandscapeOutline,
  ExpandOutline, PauseOutline, PlayOutline, VolumeHighOutline, VolumeMuteOutline,
  RefreshOutline, AlbumsOutline, LayersOutline
} from '@vicons/ionicons5'
import { fileSizeMb, isUnsupportedBrowserVideo, sizeLabel } from '../media.js'

const props = defineProps({
  item: { type: Object, required: true },
  previewUrl: { type: String, default: '' },
  posterUrl: { type: String, default: '' },
  videoUrl: { type: String, default: '' },
  resText: { type: String, default: '' },
  monitorText: { type: String, default: '1920 × 1080 (16:9)' },
  filterStyle: { type: Object, default: () => ({}) },
  fit: { type: String, default: 'cover' },
  speed: { type: Number, default: 1 },
  videoState: { type: Object, required: true }
})

const emit = defineEmits([
  'video-ref', 'play-state', 'mute-state', 'seek', 'timeupdate',
  'loadedmetadata', 'image-error', 'image-load', 'fullscreen', 'trim-after-large-video'
])

const mode = ref('raw') // raw | desktop | laptop | tablet | duo | trifold | ultrawide
const tabletLayout = ref('landscape') // landscape | portrait | dual
const duoKey = ref(0)
const triKey = ref(0)
const duoDone = ref(false)
const triDone = ref(false)
const primaryVideo = ref(null)
const secondaryVideo = ref(null)
const barEl = ref(null)
const sliderStyle = ref({ width: '0px', transform: 'translateX(0px)', opacity: 0 })
const forceLargeVideo = ref(false)
const capturedPoster = ref('')

let foldTimer = 0
let barRo = null

const MODES = [
  { key: 'raw', label: '原画', title: '无框纯享原画', icon: ExpandOutline },
  { key: 'desktop', label: '本机', title: '本机屏幕预览', icon: DesktopOutline },
  { key: 'laptop', label: '笔记本', title: '笔记本 16:10 预览', icon: LaptopOutline },
  { key: 'tablet', label: '平板', title: '平板横竖与双屏对比', icon: TabletPortraitOutline },
  { key: 'duo', label: '双折叠', title: '旗舰双折叠 Duo 3D 展开预览', icon: AlbumsOutline },
  { key: 'trifold', label: '三折叠', title: '旗舰三折叠 Z 字全景预览', icon: LayersOutline },
  { key: 'ultrawide', label: '带鱼屏', title: '21:9 超宽带鱼屏预览', icon: PhoneLandscapeOutline }
]

const mediaObjectFit = computed(() => {
  if (props.fit === 'contain') return 'contain'
  if (props.fit === 'stretch') return 'fill'
  return 'cover'
})

const mergedMediaStyle = computed(() => ({
  ...(props.filterStyle || {}),
  objectFit: mediaObjectFit.value
}))

const foldMediaStyle = computed(() => ({
  ...(props.filterStyle || {}),
  objectFit: props.fit === 'contain' ? 'contain' : props.fit === 'stretch' ? 'fill' : 'cover'
}))

// 大体积本地视频 (> 300MB) 或 Chromium 不支持封装 (.mkv/.avi) 防爆内存保护
const largeVideoMb = computed(() => fileSizeMb(props.item))
const largeVideoReason = computed(() => {
  if (!props.item || !props.item.isVideo || !props.item.localPath) return ''
  if (isUnsupportedBrowserVideo(props.item)) return '特殊封装格式'
  if (largeVideoMb.value > 300) return sizeLabel(props.item.fileMb) || `${Math.round(largeVideoMb.value)} MB`
  return ''
})
const largeVideoBlocked = computed(() => !!largeVideoReason.value && !forceLargeVideo.value)
const shouldRenderVideo = computed(() => !!props.item.isVideo && !largeVideoBlocked.value)

// 折叠动画态优先使用清晰首帧图（零额外 4K 视频解码器开销、绝对 60fps 丝滑）
const foldAnimPoster = computed(() => props.posterUrl || capturedPoster.value || props.previewUrl || '')
const usePosterInFoldAnim = computed(() => !shouldRenderVideo.value || !!foldAnimPoster.value)
const foldAnimImgSrc = computed(() => props.item.isVideo ? foldAnimPoster.value : props.previewUrl)

function captureFramePoster(e) {
  if (props.posterUrl || capturedPoster.value || largeVideoBlocked.value) return
  const v = e && e.target
  if (!v || !v.videoWidth || !v.videoHeight) return
  try {
    const scale = Math.min(1, 480 / Math.max(v.videoWidth, v.videoHeight))
    const c = document.createElement('canvas')
    c.width = Math.max(1, Math.round(v.videoWidth * scale))
    c.height = Math.max(1, Math.round(v.videoHeight * scale))
    c.getContext('2d').drawImage(v, 0, 0, c.width, c.height)
    capturedPoster.value = c.toDataURL('image/jpeg', 0.8)
  } catch (err) {}
}

function releaseVideo(v) {
  if (!v) return
  try {
    v.pause()
    v.removeAttribute('src')
    v.load()
  } catch (err) {}
}

function releaseAllVideos() {
  releaseVideo(primaryVideo.value)
  releaseVideo(secondaryVideo.value)
}

function allVideos() {
  return [primaryVideo.value, secondaryVideo.value].filter(Boolean)
}

function updateSlider() {
  nextTick(() => {
    const bar = barEl.value
    if (!bar) return
    const active = bar.querySelector('.dps-btn.on')
    if (!active) return
    sliderStyle.value = {
      width: `${active.offsetWidth}px`,
      transform: `translateX(${active.offsetLeft}px)`,
      opacity: 1
    }
  })
}

function syncVideos() {
  nextTick(() => {
    const v1 = primaryVideo.value
    emit('video-ref', v1 || null)
    const rate = Number.isFinite(Number(props.speed)) ? Number(props.speed) : 1
    const baseTime = Number(props.videoState?.time || 0)
    const shouldPlay = props.videoState ? !!props.videoState.playing : true
    for (const v of allVideos()) {
      v.playbackRate = rate
      if (v !== v1) v.muted = true
      else if (props.videoState) v.muted = !!props.videoState.muted
      if (baseTime > 0 && Math.abs((v.currentTime || 0) - baseTime) > 0.25) {
        try { v.currentTime = baseTime } catch (err) {}
      }
      if (shouldPlay) v.play().catch(() => {})
      else v.pause()
    }
  })
}

// 单一控制源：彻底消除父子双重翻转导致暂停失效的 Bug
function handleTogglePlay() {
  const p = primaryVideo.value
  if (!p) return
  const nextPlaying = p.paused
  const t = p.currentTime || 0
  for (const v of allVideos()) {
    if (v !== p) {
      v.muted = true
      if (Math.abs((v.currentTime || 0) - t) > 0.12) {
        try { v.currentTime = t } catch (err) {}
      }
    }
    if (nextPlaying) v.play().catch(() => {})
    else v.pause()
  }
  emit('play-state', nextPlaying)
}

function handleToggleMute() {
  const p = primaryVideo.value
  if (!p) return
  const nextMuted = !p.muted
  p.muted = nextMuted
  for (const v of allVideos()) {
    if (v !== p) v.muted = true
  }
  emit('mute-state', nextMuted)
}

function handleSeek(e) {
  const t = Number(e?.target?.value || 0)
  for (const v of allVideos()) {
    try { v.currentTime = t } catch (err) {}
  }
  emit('seek', t)
}

function onPrimaryTimeUpdate() {
  const p = primaryVideo.value
  if (p) {
    const t = p.currentTime || 0
    for (const v of allVideos()) {
      if (v !== p && Math.abs((v.currentTime || 0) - t) > 0.28) {
        try { v.currentTime = t } catch (err) {}
      }
    }
  }
  emit('timeupdate')
}

function startFoldAnim(target) {
  clearTimeout(foldTimer)
  foldTimer = 0
  if (target === 'duo') {
    duoDone.value = false
    duoKey.value++
    foldTimer = setTimeout(() => {
      if (mode.value === 'duo') {
        duoDone.value = true
        syncVideos()
      }
    }, 2650)
  } else if (target === 'trifold') {
    triDone.value = false
    triKey.value++
    foldTimer = setTimeout(() => {
      if (mode.value === 'trifold') {
        triDone.value = true
        syncVideos()
      }
    }, 3450)
  }
}

function setMode(k) {
  if (k === mode.value) return
  releaseAllVideos()
  mode.value = k
  if (k === 'duo' || k === 'trifold') startFoldAnim(k)
  else { clearTimeout(foldTimer); foldTimer = 0 }
}

const showDesktopOverlay = ref(false)
const foldPausedClosed = ref(false)

function replayFold() {
  foldPausedClosed.value = false
  releaseAllVideos()
  if (mode.value === 'duo') startFoldAnim('duo')
  else if (mode.value === 'trifold') startFoldAnim('trifold')
}

function toggleFoldState() {
  clearTimeout(foldTimer)
  foldTimer = 0
  if (mode.value === 'duo') {
    duoDone.value = !duoDone.value
    foldPausedClosed.value = !duoDone.value
    if (duoDone.value) syncVideos()
  } else if (mode.value === 'trifold') {
    triDone.value = !triDone.value
    foldPausedClosed.value = !triDone.value
    if (triDone.value) syncVideos()
  }
}

function fmtTime(t) {
  if (!isFinite(t) || t < 0) t = 0
  const m = Math.floor(t / 60), s = Math.floor(t % 60)
  return `${m}:${String(s).padStart(2, '0')}`
}

function fillStyle(v, min, max) {
  const p = Math.max(0, Math.min(100, ((Number(v) - min) / (max - min)) * 100))
  return { '--fill': p + '%' }
}

watch(() => props.item && props.item.id, (nextId, prevId) => {
  if (nextId !== prevId) {
    const hadForced = forceLargeVideo.value
    releaseAllVideos()
    forceLargeVideo.value = false
    capturedPoster.value = ''
    if (hadForced) emit('trim-after-large-video')
    // Keep already-unfolded duo/trifold screen open when browsing prev/next via arrow keys
    if (mode.value === 'duo' && !duoDone.value) startFoldAnim('duo')
    else if (mode.value === 'trifold' && !triDone.value) startFoldAnim('trifold')
  }
  syncVideos()
})
watch(() => [mode.value, tabletLayout.value], () => {
  syncVideos()
  updateSlider()
})
watch(() => props.speed, (s) => {
  const rate = Number.isFinite(Number(s)) ? Number(s) : 1
  for (const v of allVideos()) v.playbackRate = rate
})

onMounted(() => {
  updateSlider()
  window.addEventListener('resize', updateSlider)
  if (typeof ResizeObserver !== 'undefined' && barEl.value) {
    barRo = new ResizeObserver(updateSlider)
    barRo.observe(barEl.value)
  }
})
onBeforeUnmount(() => {
  const hadForced = forceLargeVideo.value
  forceLargeVideo.value = false
  clearTimeout(foldTimer)
  releaseAllVideos()
  capturedPoster.value = ''
  window.removeEventListener('resize', updateSlider)
  if (barRo) { barRo.disconnect(); barRo = null }
  if (hadForced) emit('trim-after-large-video')
})
</script>

<template>
  <div class="dps-root" :class="`dps-mode-${mode}`">
    <div class="dps-stage">
      <!-- 1. 原画 -->
      <div v-if="mode === 'raw'" key="mode-raw" class="dps-raw">
        <video
          v-if="shouldRenderVideo"
          ref="primaryVideo"
          :src="videoUrl"
          :poster="foldAnimPoster"
          muted
          autoplay
          loop
          playsinline
          preload="metadata"
          :style="mergedMediaStyle"
          @click="handleTogglePlay"
          @timeupdate="onPrimaryTimeUpdate"
          @loadedmetadata="emit('loadedmetadata')"
          @loadeddata="captureFramePoster"
        ></video>
        <img
          v-else-if="foldAnimImgSrc"
          :src="foldAnimImgSrc"
          crossorigin="anonymous"
          :style="mergedMediaStyle"
          @load="emit('image-load', $event)"
          @error="emit('image-error', $event)"
        />
        <div v-else class="dps-large-placeholder">超清视频壁纸 · 等待引擎播放</div>
        <div v-if="showDesktopOverlay" class="dps-desktop-sim" aria-hidden="true">
          <div class="dps-sim-icons">
            <div class="dps-sim-ico"><i></i><span>此电脑</span></div>
            <div class="dps-sim-ico"><i></i><span>回收站</span></div>
            <div class="dps-sim-ico"><i></i><span>爬爬壁纸</span></div>
            <div class="dps-sim-ico"><i></i><span>项目文档</span></div>
            <div class="dps-sim-ico"><i></i><span>截图收藏</span></div>
            <div class="dps-sim-ico"><i></i><span>常用软件</span></div>
          </div>
          <div class="dps-sim-taskbar"><i></i><i></i><i></i><i></i><i></i></div>
        </div>
      </div>

      <!-- 2. 本机 -->
      <div v-else-if="mode === 'desktop'" key="mode-desktop" class="dps-device dps-desktop">
        <div class="dps-mon-frame dps-titanium">
          <div class="dps-bezel">
            <div class="dps-screen">
              <video v-if="shouldRenderVideo" ref="primaryVideo" :src="videoUrl" :poster="foldAnimPoster" muted autoplay loop playsinline preload="metadata" :style="mergedMediaStyle" @click="handleTogglePlay" @timeupdate="onPrimaryTimeUpdate" @loadedmetadata="emit('loadedmetadata')" @loadeddata="captureFramePoster"></video>
              <img v-else-if="foldAnimImgSrc" :src="foldAnimImgSrc" crossorigin="anonymous" :style="mergedMediaStyle" @load="emit('image-load', $event)" @error="emit('image-error', $event)" />
              <div class="dps-taskbar"><span></span><i></i><i></i><i></i></div>
            </div>
          </div>
          <div class="dps-mon-chin"><i></i></div>
        </div>
        <div class="dps-mon-neck"></div>
        <div class="dps-mon-base"></div>
        <div class="dps-ground-shadow"></div>
        <div class="dps-caption">{{ monitorText }}</div>
      </div>

      <!-- 3. 笔记本 -->
      <div v-else-if="mode === 'laptop'" key="mode-laptop" class="dps-device dps-laptop">
        <div class="dps-lap-lid dps-titanium">
          <div class="dps-bezel">
            <div class="dps-lap-notch"></div>
            <div class="dps-screen">
              <video v-if="shouldRenderVideo" ref="primaryVideo" :src="videoUrl" :poster="foldAnimPoster" muted autoplay loop playsinline preload="metadata" :style="mergedMediaStyle" @click="handleTogglePlay" @timeupdate="onPrimaryTimeUpdate" @loadedmetadata="emit('loadedmetadata')" @loadeddata="captureFramePoster"></video>
              <img v-else-if="foldAnimImgSrc" :src="foldAnimImgSrc" crossorigin="anonymous" :style="mergedMediaStyle" @load="emit('image-load', $event)" @error="emit('image-error', $event)" />
            </div>
          </div>
        </div>
        <div class="dps-lap-deck"><i></i></div>
        <div class="dps-ground-shadow wide"></div>
        <div class="dps-caption">笔记本 16:10 视网膜屏</div>
      </div>

      <!-- 4. 平板（横放 / 竖放 / 并排双屏） -->
      <div v-else-if="mode === 'tablet'" key="mode-tablet" class="dps-device dps-tablet-wrap">
        <div class="dps-tablet-sub">
          <button :class="{ on: tabletLayout === 'landscape' }" @click="tabletLayout = 'landscape'">横放</button>
          <button :class="{ on: tabletLayout === 'portrait' }" @click="tabletLayout = 'portrait'">竖放</button>
          <button :class="{ on: tabletLayout === 'dual' }" @click="tabletLayout = 'dual'">并排双屏对比</button>
        </div>
        <div class="dps-tablet-row" :class="`tl-${tabletLayout}`">
          <div class="dps-tablet-frame dps-titanium" :class="tabletLayout === 'portrait' ? 'is-port' : 'is-land'">
            <div class="dps-bezel">
              <div class="dps-screen">
                <video v-if="shouldRenderVideo" ref="primaryVideo" :src="videoUrl" :poster="foldAnimPoster" muted autoplay loop playsinline preload="metadata" :style="mergedMediaStyle" @click="handleTogglePlay" @timeupdate="onPrimaryTimeUpdate" @loadedmetadata="emit('loadedmetadata')" @loadeddata="captureFramePoster"></video>
                <img v-else-if="foldAnimImgSrc" :src="foldAnimImgSrc" crossorigin="anonymous" :style="mergedMediaStyle" @load="emit('image-load', $event)" @error="emit('image-error', $event)" />
              </div>
            </div>
            <span class="dps-tab-cam"></span>
          </div>
          <div v-if="tabletLayout === 'dual'" key="tablet-dual-second" class="dps-tablet-frame dps-titanium is-port">
            <div class="dps-bezel">
              <div class="dps-screen">
                <img v-if="item.isVideo && foldAnimPoster" :src="foldAnimPoster" :style="mergedMediaStyle" />
                <video v-else-if="shouldRenderVideo" ref="secondaryVideo" :src="videoUrl" muted autoplay loop playsinline preload="metadata" :style="mergedMediaStyle" @click="handleTogglePlay"></video>
                <img v-else-if="foldAnimImgSrc" :src="foldAnimImgSrc" :style="mergedMediaStyle" />
              </div>
            </div>
            <span class="dps-tab-cam"></span>
          </div>
        </div>
        <div class="dps-ground-shadow"></div>
      </div>

      <!-- 5. 旗舰双折叠 Duo（清晰居中外屏 + 小圆镜头 → 真实 3D 翻页透背景 → 无缝 1.40:1 大屏） -->
      <div v-else-if="mode === 'duo'" :key="'mode-duo-' + duoKey" class="dps-device dps-fold-wrap dps-duo-v2" :class="{ 'is-done': duoDone, 'is-closed-hold': foldPausedClosed && !duoDone }">
        <div class="dps-duo-stage">
          <!-- 展开完成态：无缝整块一体化屏幕 + 唯一单个解码器 -->
          <div v-if="duoDone" key="duo-done" class="dps-fold-unified dps-titanium">
            <div class="dps-bezel">
              <div class="dps-screen">
                <video v-if="shouldRenderVideo" ref="primaryVideo" :src="videoUrl" :poster="foldAnimPoster" muted autoplay loop playsinline preload="metadata" :style="foldMediaStyle" @click="handleTogglePlay" @timeupdate="onPrimaryTimeUpdate" @loadedmetadata="emit('loadedmetadata')" @loadeddata="captureFramePoster"></video>
                <img v-else-if="foldAnimImgSrc" :src="foldAnimImgSrc" crossorigin="anonymous" :style="foldMediaStyle" @load="emit('image-load', $event)" @error="emit('image-error', $event)" />
                <span class="dps-crease" style="left: 50%"></span>
              </div>
            </div>
          </div>

          <!-- 3D 翻页展开态：右屏恒定清晰可见，左翼翻开瞬间实时露出后方画面 -->
          <div v-else key="duo-anim" class="dps-duo-body">
            <div class="dps-duo-panel left">
              <div class="dps-panel-face front dps-titanium-l">
                <div class="dps-bezel-l">
                  <div class="dps-screen-slice slice-2-l">
                    <img v-if="usePosterInFoldAnim" :src="foldAnimImgSrc" crossorigin="anonymous" :style="foldMediaStyle" @load="emit('image-load', $event)" @error="emit('image-error', $event)" />
                    <video v-else ref="primaryVideo" :src="videoUrl" muted autoplay loop playsinline :style="foldMediaStyle" @click="handleTogglePlay" @timeupdate="onPrimaryTimeUpdate" @loadedmetadata="emit('loadedmetadata')"></video>
                    <span class="dps-fold-shade shade-l"></span>
                  </div>
                </div>
              </div>
              <!-- 清晰居中外屏 + 精致小圆摄像头 -->
              <div class="dps-panel-face back dps-cover-outer dps-titanium">
                <div class="dps-bezel">
                  <div class="dps-cover-screen">
                    <img v-if="usePosterInFoldAnim" :src="foldAnimImgSrc" :style="filterStyle" class="dps-cover-media" />
                    <div v-else class="dps-cover-fallback"></div>
                    <span class="dps-cover-frost"></span>
                    <span class="dps-cover-dot"></span>
                  </div>
                </div>
              </div>
            </div>
            <div class="dps-duo-panel right">
              <div class="dps-panel-face front dps-titanium-r">
                <div class="dps-bezel-r">
                  <div class="dps-screen-slice slice-2-r">
                    <img v-if="usePosterInFoldAnim" :src="foldAnimImgSrc" :style="foldMediaStyle" />
                    <div v-else class="dps-cover-fallback"></div>
                    <span class="dps-fold-shade shade-r"></span>
                  </div>
                </div>
              </div>
            </div>
          </div>
        </div>
        <div class="dps-ground-shadow dps-duo-shadow" :class="{ 'is-done': duoDone }"></div>
        <div class="dps-caption">旗舰双折叠 Duo · 1.40:1 无缝展开预览</div>
      </div>

      <!-- 6. 旗舰三折叠（清晰居中外屏 + 迷你单圆孔 → 两段式 Z 字翻页透背景 → 无缝 1.42:1 全景屏） -->
      <div v-else-if="mode === 'trifold'" :key="'mode-tri-' + triKey" class="dps-device dps-fold-wrap dps-tri-v2" :class="{ 'is-done': triDone, 'is-closed-hold': foldPausedClosed && !triDone }">
        <div class="dps-tri-stage">
          <!-- 展开完成态：无缝整块一体化三折大屏 + 唯一单个解码器 -->
          <div v-if="triDone" key="tri-done" class="dps-fold-unified is-tri dps-titanium">
            <div class="dps-bezel">
              <div class="dps-screen">
                <video v-if="shouldRenderVideo" ref="primaryVideo" :src="videoUrl" :poster="foldAnimPoster" muted autoplay loop playsinline preload="metadata" :style="foldMediaStyle" @click="handleTogglePlay" @timeupdate="onPrimaryTimeUpdate" @loadedmetadata="emit('loadedmetadata')" @loadeddata="captureFramePoster"></video>
                <img v-else-if="foldAnimImgSrc" :src="foldAnimImgSrc" crossorigin="anonymous" :style="foldMediaStyle" @load="emit('image-load', $event)" @error="emit('image-error', $event)" />
                <span class="dps-crease" style="left: 33.333%"></span>
                <span class="dps-crease" style="left: 66.666%"></span>
              </div>
            </div>
          </div>

          <!-- 两段式 Z 字 3D 翻页展开态 -->
          <div v-else key="tri-anim" class="dps-tri-body">
            <!-- 左翼（第一段：清晰外屏 + 迷你单圆孔 → 向前翻开露出中屏） -->
            <div class="dps-tri-wing left">
              <div class="dps-panel-face front dps-titanium-l">
                <div class="dps-bezel-l">
                  <div class="dps-screen-slice slice-3-l">
                    <img v-if="usePosterInFoldAnim" :src="foldAnimImgSrc" crossorigin="anonymous" :style="foldMediaStyle" @load="emit('image-load', $event)" @error="emit('image-error', $event)" />
                    <video v-else ref="primaryVideo" :src="videoUrl" muted autoplay loop playsinline :style="foldMediaStyle" @click="handleTogglePlay" @timeupdate="onPrimaryTimeUpdate" @loadedmetadata="emit('loadedmetadata')"></video>
                    <span class="dps-fold-shade tri-shade-l"></span>
                  </div>
                </div>
              </div>
              <div class="dps-panel-face back dps-cover-outer dps-titanium">
                <div class="dps-bezel">
                  <div class="dps-cover-screen">
                    <img v-if="usePosterInFoldAnim" :src="foldAnimImgSrc" :style="filterStyle" class="dps-cover-media" />
                    <div v-else class="dps-cover-fallback"></div>
                    <span class="dps-cover-frost"></span>
                    <span class="dps-cover-dot"></span>
                  </div>
                </div>
              </div>
            </div>

            <!-- 中屏（恒定清晰蓄势待发，左翼翻开瞬间立即显露） -->
            <div class="dps-tri-center">
              <div class="dps-panel-face front dps-titanium-m">
                <div class="dps-bezel-m">
                  <div class="dps-screen-slice slice-3-m">
                    <img v-if="usePosterInFoldAnim" :src="foldAnimImgSrc" :style="foldMediaStyle" />
                    <div v-else class="dps-cover-fallback"></div>
                  </div>
                </div>
              </div>
            </div>

            <!-- 右翼（第二段：从后方 Z 字向后翻开至 0deg） -->
            <div class="dps-tri-wing right">
              <div class="dps-panel-face front dps-titanium-r">
                <div class="dps-bezel-r">
                  <div class="dps-screen-slice slice-3-r">
                    <img v-if="usePosterInFoldAnim" :src="foldAnimImgSrc" :style="foldMediaStyle" />
                    <div v-else class="dps-cover-fallback"></div>
                    <span class="dps-fold-shade tri-shade-r"></span>
                  </div>
                </div>
              </div>
              <div class="dps-panel-face back dps-cover-outer dps-titanium">
                <div class="dps-bezel">
                  <div class="dps-cover-screen">
                    <img v-if="usePosterInFoldAnim" :src="foldAnimImgSrc" :style="filterStyle" class="dps-cover-media" />
                    <div v-else class="dps-cover-fallback"></div>
                    <span class="dps-cover-frost"></span>
                  </div>
                </div>
              </div>
            </div>
          </div>
        </div>
        <div class="dps-ground-shadow dps-tri-shadow" :class="{ 'is-done': triDone }"></div>
        <div class="dps-caption">旗舰三折叠 · 1.42:1 Z 字全景预览</div>
      </div>

      <!-- 7. 带鱼屏 21:9 -->
      <div v-else-if="mode === 'ultrawide'" key="mode-ultrawide" class="dps-device dps-ultrawide">
        <div class="dps-uw-frame dps-titanium">
          <div class="dps-bezel">
            <div class="dps-screen">
              <video v-if="shouldRenderVideo" ref="primaryVideo" :src="videoUrl" :poster="foldAnimPoster" muted autoplay loop playsinline preload="metadata" :style="mergedMediaStyle" @click="handleTogglePlay" @timeupdate="onPrimaryTimeUpdate" @loadedmetadata="emit('loadedmetadata')" @loadeddata="captureFramePoster"></video>
              <img v-else-if="foldAnimImgSrc" :src="foldAnimImgSrc" crossorigin="anonymous" :style="mergedMediaStyle" @load="emit('image-load', $event)" @error="emit('image-error', $event)" />
              <div class="dps-taskbar"><span></span><i></i><i></i><i></i></div>
            </div>
          </div>
        </div>
        <div class="dps-mon-neck"></div>
        <div class="dps-mon-base wide"></div>
        <div class="dps-ground-shadow wide"></div>
        <div class="dps-caption">21:9 超宽带鱼屏（3440 × 1440）</div>
      </div>

      <div v-if="largeVideoBlocked" class="dps-large-banner">
        <span>超清大文件（{{ largeVideoReason }}），为节省内存已禁用浏览器重复解码，点「设为壁纸」直接由底层 D3D11 硬件引擎丝滑播放</span>
        <button class="dps-large-btn" @click="forceLargeVideo = true">仍要在此预览</button>
      </div>
    </div>

    <!-- 角标与全屏预览悬浮按钮 -->
    <div class="dm-badges">
      <span class="badge" :class="{ video: item.isVideo }">{{ item.isVideo ? '动态视频' : '静态图片' }}</span>
      <span class="badge" v-if="item.rw">{{ resText }}</span>
    </div>
    <button class="dps-fs-btn" title="全屏无干扰预览" @click.stop="emit('fullscreen')">
      <ExpandOutline class="ico" />
      <span>全屏无干扰预览</span>
    </button>

    <!-- 视频播放条 -->
    <div v-if="shouldRenderVideo" class="dm-controls dps-video-bar">
      <button class="mini-btn" @click="handleTogglePlay">
        <PauseOutline v-if="videoState.playing" class="ico" /><PlayOutline v-else class="ico" />
      </button>
      <input class="dm-progress" type="range" min="0" :max="videoState.duration || 1" step="0.01" :value="videoState.time"
             :style="fillStyle(videoState.time, 0, videoState.duration || 1)" @input="handleSeek" />
      <span class="time">{{ fmtTime(videoState.time) }} / {{ fmtTime(videoState.duration) }}</span>
      <button class="mini-btn" @click="handleToggleMute">
        <VolumeHighOutline v-if="!videoState.muted" class="ico" /><VolumeMuteOutline v-else class="ico" />
      </button>
    </div>

    <!-- 底部悬浮设备切换胶囊栏（紧凑防溢出 + 丝滑滑动指示条） -->
    <div ref="barEl" class="dps-bar">
      <span class="dps-slider" :style="sliderStyle" aria-hidden="true"></span>
      <button
        v-for="m in MODES"
        :key="m.key"
        class="dps-btn"
        :class="{ on: mode === m.key }"
        :title="m.title"
        @click="setMode(m.key)"
      >
        <component :is="m.icon" class="ico" />
        <span>{{ m.label }}</span>
      </button>
      <template v-if="mode === 'raw'">
        <span class="dps-bar-sep"></span>
        <button class="dps-btn dps-toggle" :class="{ 'is-active': showDesktopOverlay }" title="叠加模拟桌面图标与任务栏，提前检查壁纸观感" @click="showDesktopOverlay = !showDesktopOverlay">
          <DesktopOutline class="ico" />
          <span>桌面图标</span>
        </button>
      </template>
      <template v-if="mode === 'duo' || mode === 'trifold'">
        <span class="dps-bar-sep"></span>
        <button class="dps-btn dps-toggle" :class="{ 'is-active': (mode === 'duo' ? !duoDone : !triDone) }" title="在折叠外屏与展开大屏之间直接切换" @click="toggleFoldState">
          <span>{{ (mode === 'duo' ? duoDone : triDone) ? '看折叠态' : '看展开态' }}</span>
        </button>
        <button class="dps-btn replay" title="重播 3D 折叠展开动画" @click="replayFold">
          <RefreshOutline class="ico" />
          <span>重播</span>
        </button>
      </template>
    </div>
  </div>
</template>
