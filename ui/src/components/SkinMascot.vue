<script setup>
import TownMark from './TownMark.vue'
import { computed, onBeforeUnmount, ref, watch } from 'vue'
import { ColorPaletteOutline, CropOutline, ExpandOutline, ImageOutline, RefreshOutline } from '@vicons/ionicons5'

const props = defineProps({
  skin: { type: String, default: 'obsidian' },
  mascotKey: { type: String, default: '' },
  pet: { type: Object, default: null },
  canSwap: Boolean,
  uploadKey: { type: String, default: '' },
  collapsed: Boolean,
  statusText: { type: String, default: '影院画廊' },
  customSrc: { type: String, default: '' },
  customFit: { type: String, default: '' },
  customTitle: { type: String, default: '' },
  customSub: { type: String, default: '' },
  customSpeech: { type: String, default: '' },
  perf: { type: Object, default: () => ({ workingSetMb: 0, privateMb: 0, mode: 'idle', paused: false, sceneFps: 30 }) },
  weather: { type: Object, default: null }
})
const emit = defineEmits(['open-workshop', 'pick-mascot', 'clear-mascot', 'drop-mascot', 'change-fit', 'trim-memory', 'toggle-source', 'start-import'])

const fallback = { title: '我的小伙伴', sub: '点击互动', speech: '今天也陪着你。' }
const showPet = computed(() => !!props.pet && !props.customSrc)
const imageState = ref('loading')
const swapLabel = computed(() => showPet.value ? '用回原图' : '使用主题角色')
const active = ref(false)
const bubbleVisible = ref(false)
const dynamicSpeech = ref('')
const pokeIndex = ref(0)
const dragHover = ref(false)
const tilt = ref({ rx: 0, ry: 0 })
const fitMode = ref('contain')

const memMb = computed(() => {
  const ws = Number(props.perf?.workingSetMb || 0)
  const priv = Number(props.perf?.privateMb || 0)
  return Math.max(0, Math.round(ws > 0 ? ws : priv))
})
const memLevel = computed(() => {
  if (memMb.value > 260) return 'high'
  if (memMb.value >= 120) return 'warn'
  return 'ok'
})
const hudModeLabel = computed(() => {
  const p = props.perf || {}
  if (p.paused) return '已暂停'
  if (p.mode === 'scene') return `互动 ${p.sceneFps || 30}fps`
  if (p.mode === 'video') return '硬解播放'
  return '原生低占'
})
function fitStorageKey() {
  return `ccwall.mascotFit.${props.mascotKey || props.skin || 'obsidian'}`
}
function loadFitMode() {
  if (props.customFit === 'cover' || props.customFit === 'contain') {
    fitMode.value = props.customFit
    return
  }
  try {
    const v = localStorage.getItem(fitStorageKey())
    fitMode.value = v === 'cover' ? 'cover' : 'contain'
  } catch (err) {
    fitMode.value = 'contain'
  }
}
function toggleFit() {
  fitMode.value = fitMode.value === 'cover' ? 'contain' : 'cover'
  try { localStorage.setItem(fitStorageKey(), fitMode.value) } catch (err) {}
  emit('change-fit', fitMode.value)
}
watch(() => [props.mascotKey, props.skin, props.customFit], loadFitMode, { immediate: true })
const info = computed(() => {
  const base = props.pet
    ? { title: showPet.value ? props.pet.name : '我的角色', sub: '点击互动', speech: showPet.value ? props.pet.greeting : '今天也陪着你。' }
    : fallback
  return {
    title: props.customTitle || base.title,
    sub: props.customSub || props.statusText || base.sub,
    speech: dynamicSpeech.value || props.customSpeech || base.speech
  }
})
const tiltStyle = computed(() => ({
  '--ms-rx': `${tilt.value.rx}deg`,
  '--ms-ry': `${tilt.value.ry}deg`
}))
let jumpFrame = 0
let actTimer = 0
let bubTimer = 0

function onMove(e) {
  if (showPet.value || props.collapsed) return
  const r = e.currentTarget.getBoundingClientRect()
  const x = (e.clientX - r.left) / Math.max(1, r.width) - 0.5
  const y = (e.clientY - r.top) / Math.max(1, r.height) - 0.5
  tilt.value = { rx: (-y * 10).toFixed(1), ry: (x * 12).toFixed(1) }
}
function onLeave() { if (!showPet.value) tilt.value = { rx: 0, ry: 0 } }
function onDragOver(e) {
  if (e.dataTransfer && Array.from(e.dataTransfer.types || []).includes('Files')) {
    e.preventDefault()
    e.stopPropagation()
    dragHover.value = true
  }
}
function onDragLeave(e) {
  e.stopPropagation()
  dragHover.value = false
}
function onDrop(e) {
  dragHover.value = false
  const f = e.dataTransfer && e.dataTransfer.files && e.dataTransfer.files[0]
  if (!f) return
  if (!/\.(png|gif|webp|jpe?g)$/i.test(f.name || '')) return
  e.preventDefault()
  e.stopPropagation()
  const targetKey = props.uploadKey || props.mascotKey || props.skin || 'obsidian'
  emit('start-import')
  const wv = window.chrome && window.chrome.webview
  if (wv && typeof wv.postMessageWithAdditionalObjects === 'function') {
    try {
      wv.postMessageWithAdditionalObjects(JSON.stringify({ cmd: 'drop_mascot', skin: targetKey }), [f])
      return
    } catch (err) { /* fallback to FileReader */ }
  }
  const extMatch = (f.name || '').match(/\.(png|gif|webp|jpe?g)$/i)
  const ext = extMatch ? '.' + extMatch[1].toLowerCase() : '.png'
  const reader = new FileReader()
  reader.onload = () => {
    const res = String(reader.result || '')
    const idx = res.indexOf('base64,')
    if (idx >= 0) emit('drop-mascot', { targetKey, ext, base64: res.slice(idx + 7), dataUrl: res })
  }
  reader.readAsDataURL(f)
}

function triggerJumpWithSpeech(text) {
  dynamicSpeech.value = text || ''
  active.value = false
  clearTimeout(actTimer)
  clearTimeout(bubTimer)
  cancelAnimationFrame(jumpFrame)
  jumpFrame = requestAnimationFrame(() => {
    active.value = true
    bubbleVisible.value = true
    actTimer = setTimeout(() => { active.value = false }, 1050)
    bubTimer = setTimeout(() => {
      bubbleVisible.value = false
      dynamicSpeech.value = ''
    }, 2400)
  })
}

let comboCount = 0
let comboAt = 0

function poke() {
  const now = Date.now()
  if (now - comboAt < 1400) comboCount += 1
  else comboCount = 1
  comboAt = now
  if (props.pet) {
    const special = comboCount >= 5
    if (special) comboCount = 0
    const text = special
      ? (showPet.value ? props.pet.extra : '再给你一个拥抱！')
      : props.customSpeech || (showPet.value ? props.pet.greeting : '今天也陪着你。')
    triggerJumpWithSpeech(text)
    return
  }
  if (comboCount >= 5) {
    comboCount = 0
    triggerJumpWithSpeech('送你一朵小花，今天也辛苦啦！')
    return
  }
  if (props.customSpeech) {
    triggerJumpWithSpeech(props.customSpeech)
    return
  }
  const base = fallback.speech
  const w = props.weather || {}
  const lines = [base]
  if (memMb.value > 0) {
    lines.push(memMb.value < 120 ? `当前仅占 ${memMb.value} MB，轻盈省电！` : `现在占了 ${memMb.value} MB，点下方可一键整理`)
  }
  if (w.desc) {
    const t = Math.round(Number(w.temp ?? 22))
    lines.push(t <= 0 ? `外面 ${t}°C 结冰啦，去池塘破冰喂鱼吧` : `${w.city || '今天'}${w.desc} ${t}°C，换张好心情壁纸吧`)
  }
  const idx = pokeIndex.value % lines.length
  pokeIndex.value += 1
  triggerJumpWithSpeech(lines[idx])
}

let trimWaitTimer = 0
let waitingTrimPerf = false

watch(memMb, (nv) => {
  if (!waitingTrimPerf) return
  waitingTrimPerf = false
  clearTimeout(trimWaitTimer)
  trimWaitTimer = 0
  triggerJumpWithSpeech(nv > 0 ? `已整理内存 · ${nv} MB` : '已请求整理内存')
})

function onTrimClick() {
  waitingTrimPerf = true
  clearTimeout(trimWaitTimer)
  emit('trim-memory')
  trimWaitTimer = setTimeout(() => {
    if (!waitingTrimPerf) return
    waitingTrimPerf = false
    triggerJumpWithSpeech('已请求整理内存')
  }, 420)
}

function openWorkshop(e) {
  if (e) e.stopPropagation()
  emit('open-workshop')
}

onBeforeUnmount(() => {
  cancelAnimationFrame(jumpFrame)
  clearTimeout(actTimer)
  clearTimeout(bubTimer)
  clearTimeout(trimWaitTimer)
})
</script>

<template>
  <div
    class="skin-mascot"
    :class="[`ms-${skin}`, { collapsed, 'is-poked': active, 'is-custom': !!customSrc, 'is-drop': dragHover, 'is-pet': showPet }]"
    :style="tiltStyle"
    :title="collapsed ? `${info.title} · 点击互动，双击换肤` : `${info.title} · ${info.sub}`"
    @click="poke"
    @dblclick.stop="openWorkshop"
    @mousemove="onMove"
    @mouseleave="onLeave"
    @dragover="onDragOver"
    @dragleave="onDragLeave"
    @drop="onDrop"
  >
    <!-- 语音气泡 -->
    <Transition name="ms-bub">
      <div v-if="bubbleVisible && !collapsed" class="ms-bubble" role="status">{{ info.speech }}</div>
    </Transition>

    <!-- 悬停右上角快捷更换/切换比例/恢复自定义角色图按钮 -->
    <div v-if="!collapsed" class="ms-tools" @click.stop @dblclick.stop>
      <button v-if="customSrc" class="ms-tool-btn" :class="{ on: fitMode === 'cover' }" title="切换显示比例（完整适应 / 裁切铺满）" @click="toggleFit">
        <CropOutline v-if="fitMode === 'cover'" class="ico" /><ExpandOutline v-else class="ico" />
      </button>
      <button class="ms-tool-btn" title="更换小伙伴图片（PNG / GIF / WebP，也可直接拖入）" @click="emit('pick-mascot')">
        <ImageOutline class="ico" />
      </button>
      <button v-if="canSwap" class="ms-tool-btn ms-choice" :title="swapLabel" :aria-label="swapLabel" @click="emit('toggle-source')">
        <RefreshOutline class="ico" />
      </button>
      <button v-else-if="customSrc" class="ms-tool-btn" title="恢复默认角色" @click="emit('clear-mascot')">
        <RefreshOutline class="ico" />
      </button>
    </div>

    <!-- 互动特效光环 -->
    <div v-if="active && !collapsed && !showPet" class="ms-fx-burst" aria-hidden="true"></div>

    <!-- 角色舞台画布 -->
    <div class="ms-stage" role="button" tabindex="0" :aria-label="info.title + '，点击互动，双击打开主题工坊'"
         @keydown.enter.stop.prevent="!$event.repeat && poke()" @keydown.space.stop.prevent="!$event.repeat && poke()">
      <div v-if="!showPet" class="ms-glow" aria-hidden="true"></div>
      <div v-if="showPet" class="ms-pet-art" :data-pet="pet.id">
        <img v-if="imageState !== 'error'" class="ms-pet-img" :class="{ ready: imageState === 'ready' }"
             :src="pet.src" :alt="pet.name" draggable="false" decoding="async"
             @load="imageState = 'ready'" @error="imageState = 'error'" />
        <ImageOutline v-if="imageState === 'error'" class="ms-missing" role="img" aria-label="角色图片暂不可用" />
      </div>

      <!-- 自定义动漫角色图（PNG / GIF / WebP） -->
      <div v-else-if="customSrc" class="ms-custom-wrap" :class="{ 'fit-cover': fitMode === 'cover' }">
        <img v-if="imageState !== 'error'" :class="['ms-custom-img', { 'ms-body-bob': fitMode !== 'cover' }]"
             :style="{ visibility: imageState === 'ready' ? 'visible' : 'hidden' }"
             :src="customSrc" :alt="info.title" draggable="false" @load="imageState = 'ready'" @error="imageState = 'error'" />
        <ImageOutline v-else class="ms-missing" role="img" aria-label="角色图片暂不可用" />
      </div>

      <TownMark v-else class="ms-svg town-fallback" :skin="skin" />
    </div>

    <!-- 底部名牌与一键换肤小按钮（展开态显示） -->
    <div v-if="!collapsed" class="ms-foot">
      <div class="ms-meta">
        <b>{{ info.title }}</b>
        <span>{{ info.sub }}</span>
      </div>
      <button class="ms-swap" @dblclick.stop title="打开主题工坊" @click="openWorkshop">
        <ColorPaletteOutline class="ico" />
      </button>
    </div>

    <!-- 实时内存与性能微胶囊（展开态显示，点击一键释放空闲内存） -->
    <button
      v-if="!collapsed"
      type="button"
      class="ms-hud"
      @dblclick.stop
      title="点击一键整理空闲内存（不会删除已缓存壁纸）"
      @click.stop="onTrimClick"
    >
      <span class="ms-hud-left">
        <i class="ms-hud-dot" :class="memLevel"></i>
        <span>{{ memMb > 0 ? `内存 ${memMb} MB` : '内存低占' }}</span>
      </span>
      <span class="ms-hud-mode">{{ hudModeLabel }}</span>
    </button>
  </div>
</template>
