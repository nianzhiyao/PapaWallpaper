<script setup>
import { computed, nextTick, onMounted, onBeforeUnmount, ref, watch } from 'vue'
import {
  CheckmarkOutline, ExpandOutline, Heart, HeartOutline, ImageOutline, VideocamOutline
} from '@vicons/ionicons5'
import { fileSizeMb, friendlyMediaTitle, isUnsupportedBrowserVideo, resLabel, sizeLabel, thumbSrc, videoSrc } from '../media.js'

const props = defineProps({
  layoutMetrics: { type: Object, default: null },
  item: { type: Object, required: true },
  kind: { type: String, default: 'home' },
  fav: Boolean,
  previewMode: { type: String, default: 'hover' },
  autoPlay: Boolean,
  busy: Boolean,
  active: Boolean,
  selecting: Boolean,
  selected: Boolean,
  applying: Boolean
})
const emit = defineEmits(['open', 'apply', 'fav', 'menu', 'hover', 'leave'])

const hovering = ref(false)
const hoverReady = ref(false)
const progress = ref(0)
const imgError = ref(false)
const videoError = ref(false)
const videoRes = ref('')
const videoEl = ref(null)
const posterVideoEl = ref(null)
const cardEl = ref(null)
let hoverTimer = null
let cardRect = null
let moveRaf = 0
let lastPointerX = 0
let lastPointerY = 0

const isVideo = computed(() => !!props.item.isVideo)
const isLocal = computed(() => props.item.provider === 'local' || !!props.item.localPath)
const sizeMb = computed(() => fileSizeMb(props.item))
const unsupportedVid = computed(() => isUnsupportedBrowserVideo(props.item))
const blockHoverDecode = computed(() => isVideo.value && isLocal.value && (sizeMb.value > 250 || unsupportedVid.value))
// No metadata decode for overscan cards or while the grid is moving.
const inView = ref(false)
const imageRequested = ref(false)
const posterReady = ref(false)
let observer, posterDelay, initialViewRaf = 0
onMounted(() => {
  observer = new IntersectionObserver(([entry]) => {
    inView.value = entry.isIntersecting
    if (inView.value) imageRequested.value = true
    clearTimeout(posterDelay)
    if (!inView.value) posterReady.value = false
    else if (isVideo.value) posterDelay=setTimeout(()=>posterReady.value=true,250)
  })
  observer.observe(cardEl.value)
  // Chromium/WebView2's native lazy loading can defer freshly mounted gallery
  // images until a scroll. Explicitly request visible thumbnails on first layout,
  // without requesting the virtual window's offscreen overscan or video previews.
  initialViewRaf = requestAnimationFrame(() => {
    initialViewRaf = 0
    const el = cardEl.value
    if (!el || imageRequested.value) return
    const r = el.getBoundingClientRect()
    const sc = el.closest('.scroll')?.getBoundingClientRect()
    if (r.width > 0 && r.height > 0 &&
        r.bottom > Math.max(0, sc?.top ?? 0) &&
        r.top < Math.min(window.innerHeight, sc?.bottom ?? window.innerHeight) &&
        r.right > Math.max(0, sc?.left ?? 0) &&
        r.left < Math.min(window.innerWidth, sc?.right ?? window.innerWidth)) {
      imageRequested.value = true
    }
  })
})
const allowPosterVideo = computed(() => posterReady.value && !props.busy && !playing.value && isVideo.value && !thumbSrc(props.item) && !videoError.value && (!isLocal.value || (sizeMb.value <= 150 && !unsupportedVid.value)))
const playing = computed(() => !props.selecting && !props.busy && inView.value && isVideo.value && !videoError.value && !blockHoverDecode.value && (props.previewMode === 'auto' ? props.autoPlay : hoverReady.value))
const badgeText = computed(() => {
  if (props.item.builtinWallpaper === true) return '爬爬原创'
  if (props.item.provider === 'local') return sizeMb.value >= 250 ? '大文件' : '本地'
  if (props.item.isVideo) return '视频'
  if (Number(props.item.rw) >= 3840) return '4K'
  return ''
})
const displayRes = computed(() => {
  if (props.item.rw && props.item.rh) return `${props.item.rw}×${props.item.rh}`
  if (videoRes.value) return videoRes.value
  return resLabel(props.item)
})
const cardTitle = computed(() => friendlyMediaTitle(props.item, -1))

function releaseVideoEl(v) {
  if (!v || !v.hasAttribute('src')) return
  try {
    v.pause()
    v.removeAttribute('src')
    v.load()
  } catch (err) {}
}

function playVideo() {
  if (blockHoverDecode.value) return
  nextTick(() => {
    const v = videoEl.value
    if (!v) return
    v.muted = true
    v.play().catch(() => {})
  })
}
function onEnter() {
  hovering.value = true
  emit('hover', props.item)
  cardRect = null
  if (!isVideo.value || props.previewMode === 'auto' || blockHoverDecode.value) return
  clearTimeout(hoverTimer)
  hoverTimer = setTimeout(() => {
    hoverReady.value = true
  }, 320)
}
function onLeave() {
  hovering.value = false
  emit('leave', props.item)
  cardRect = null
  if (moveRaf) { cancelAnimationFrame(moveRaf); moveRaf = 0 }
  clearTimeout(hoverTimer)

  hoverReady.value = false
  progress.value = 0
  const el = cardEl.value
  if (el && !isLocal.value) {
    el.style.setProperty('--rx', '0deg')
    el.style.setProperty('--ry', '0deg')
  }
}
function onMove(e) {
  lastPointerX = e.clientX
  lastPointerY = e.clientY
  if (moveRaf || isLocal.value) return
  moveRaf = requestAnimationFrame(() => {
    moveRaf = 0
    const el = cardEl.value
    if (!el) return
    const r = cardRect || el.getBoundingClientRect()
    cardRect = r
    if (!r.width || !r.height) return
    const x = Math.max(0, Math.min(1, (lastPointerX - r.left) / r.width))
    const y = Math.max(0, Math.min(1, (lastPointerY - r.top) / r.height))
    el.style.setProperty('--mx', (x * 100).toFixed(1) + '%')
    el.style.setProperty('--my', (y * 100).toFixed(1) + '%')
    el.style.setProperty('--rx', ((y - 0.5) * -5.5).toFixed(2) + 'deg')
    el.style.setProperty('--ry', ((x - 0.5) * 7).toFixed(2) + 'deg')
  })
}
function onTime() {
  const v = videoEl.value
  if (!v || !Number.isFinite(v.duration) || v.duration <= 0) return
  progress.value = Math.max(0, Math.min(100, (v.currentTime / v.duration) * 100))
}
function onMeta(e) {
  progress.value = 0
  const v = (e && e.target) || videoEl.value
  if (v && v.videoWidth && v.videoHeight) videoRes.value = `${v.videoWidth}×${v.videoHeight}`
  playVideo()
}
function onPosterVideoMeta(e) {
  const v = e && e.target
  if (v && v.videoWidth && v.videoHeight) videoRes.value = `${v.videoWidth}×${v.videoHeight}`
}
function onImageError() { imgError.value = true }
function onVideoError(e) { if (e.target.hasAttribute("src")) videoError.value = true }

watch(() => props.item.id, () => {
  clearTimeout(hoverTimer)
  releaseVideoEl(videoEl.value)
  releaseVideoEl(posterVideoEl.value)
  hovering.value = false
  hoverReady.value = false
  progress.value = 0
  imageRequested.value = inView.value
  imgError.value = false
  videoError.value = false
  videoRes.value = ''
})
watch(() => thumbSrc(props.item), () => { imgError.value = false })
watch(playing, (v) => {
  if (v) playVideo()
  else {
    releaseVideoEl(videoEl.value)
    progress.value = 0
  }
})
onBeforeUnmount(() => {
  observer?.disconnect()
  if (initialViewRaf) cancelAnimationFrame(initialViewRaf)
  clearTimeout(posterDelay)
  clearTimeout(hoverTimer)
  if (moveRaf) { cancelAnimationFrame(moveRaf); moveRaf = 0 }
  releaseVideoEl(videoEl.value)
  releaseVideoEl(posterVideoEl.value)
})
</script>

<template>
  <article
    ref="cardEl"
    class="card"
    :class="[`kind-${kind}`, { 'is-video': isVideo, 'is-local': item.provider === 'local', 'is-playing': playing, 'is-active': active, 'is-applying': applying }]"
    :data-id="item.id"
    :data-selected="selecting ? selected : undefined"
    :tabindex="selecting ? 0 : undefined"
    :role="selecting ? 'checkbox' : undefined"
    :aria-checked="selecting ? selected : undefined"
    :aria-label="selecting ? cardTitle : undefined"
    @keydown.space.self.prevent="selecting && $emit('open', item, $event)"
    @keydown.enter.self.prevent="selecting && $emit('open', item, $event)"
    :data-gl-card-variant="layoutMetrics?.variant"
    @click="$emit('open', item, $event)"
    @dblclick.stop="!selecting && $emit('apply', item)"
    @mousemove="onMove"
    @mouseenter="onEnter"
    @mouseleave="onLeave"
    @contextmenu.prevent="$emit('menu', item, $event)"
  >
    <div class="thumb-wrap">
      <img v-if="imageRequested && thumbSrc(item) && !imgError" class="thumb" :src="thumbSrc(item)" loading="eager" decoding="async" draggable="false" @error="onImageError" />
      <video v-else-if="allowPosterVideo" ref="posterVideoEl" class="thumb" :src="videoSrc(item)" muted preload="metadata" playsinline @loadedmetadata="onPosterVideoMeta" @error="onVideoError"></video>
      <div v-else class="thumb-fallback">
        <component :is="isVideo ? VideocamOutline : ImageOutline" class="ico" />
        <span>{{ imgError ? '缩略图加载失败' : thumbSrc(item) ? '等待载入缩略图…' : blockHoverDecode ? '大文件 · 双击直交硬件引擎秒播' : (isVideo ? '双击直交硬件引擎播放' : '正在生成轻量缩略图…') }}</span>
      </div>

      <video
        v-if="playing"
        ref="videoEl"
        class="thumb thumb-video show"
        :src="videoSrc(item)"
        autoplay
        muted
        loop
        playsinline
        preload="metadata"
        @timeupdate="onTime"
        @loadedmetadata="onMeta"
        @error="onVideoError"
      ></video>

      <span v-if="blockHoverDecode && hovering" class="card-large-tip">大文件 · 双击直交硬件引擎秒播</span>
      <span class="card-shade"></span>
      <span v-if="badgeText && (!layoutMetrics || layoutMetrics.badges)" class="badge" :class="{ video: item.isVideo, local: item.provider === 'local', uhd: !item.isVideo && item.provider !== 'local' && Number(item.rw) >= 3840 }">
        <VideocamOutline v-if="item.isVideo" class="ico" />
        {{ badgeText }}
      </span>
      <span v-if="selecting" class="batch-check" aria-hidden="true"><CheckmarkOutline v-if="selected" /></span>
      <button v-else class="fav-btn" :class="{ on: fav }" title="收藏" @click.stop="$emit('fav', item)">
        <Heart v-if="fav" class="ico" /><HeartOutline v-else class="ico" />
      </button>
      <span v-if="applying" class="card-applying-pill">应用中…</span>
      <span v-else-if="active" class="card-active" title="当前桌面壁纸"><svg viewBox="0 0 16 16" aria-hidden="true"><path d="m3 8 3.3 3.4L13 4.6" fill="none" stroke="currentColor" stroke-width="2.2" stroke-linecap="round" stroke-linejoin="round"/></svg>使用中</span>

      <div v-if="!selecting" class="hover-bar">
        <div class="hover-meta">
          <span class="hover-title">{{ cardTitle }}</span>
          <span class="hover-res">{{ displayRes }}<template v-if="item.fileMb"> · {{ sizeLabel(item.fileMb) }}</template></span>
        </div>
        <div class="hover-actions">
          <button class="hover-apply" :disabled="applying" @click.stop="$emit('apply', item)">
            <CheckmarkOutline class="ico" /><span>{{ applying ? '应用中…' : '应用' }}</span>
          </button>
          <button class="hover-detail" title="详情" @click.stop="$emit('open', item, $event)">
            <ExpandOutline class="ico" />
          </button>
        </div>
      </div>
      <span v-if="isVideo && playing" class="card-progress"><i :style="{ width: progress + '%' }"></i></span>
    </div>
    <div v-if="layoutMetrics && layoutMetrics.caption" class="gl-card-caption">
      <span class="gl-card-title">{{cardTitle}}</span>
      <span v-if="layoutMetrics.details" class="gl-card-details">{{displayRes}}</span>
    </div>
  </article>
</template>

<style scoped>
.card[data-selected]{cursor:pointer;user-select:none}
.card[data-selected="true"]{outline:3px solid var(--accent);outline-offset:2px}
.batch-check{position:absolute;right:10px;top:10px;width:24px;height:24px;border-radius:7px;z-index:6;display:grid;place-items:center;box-sizing:border-box;background:#10182866;color:#fff;border:2px solid #fff;box-shadow:0 1px 6px #0005;pointer-events:none}
.card[data-selected="true"] .batch-check{background:var(--accent)}
.batch-check svg{width:18px;height:18px;stroke-width:3}
</style>
