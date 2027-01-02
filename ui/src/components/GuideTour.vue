<script setup>
import { ref, watch, nextTick, onMounted, onBeforeUnmount } from 'vue'
import { ArrowForwardOutline, ChevronDownOutline, Paw } from '@vicons/ionicons5'

const props = defineProps({ step: Object, index: Number, total: Number, chapters: Array })
const emit = defineEmits(['next', 'back', 'skip', 'jump'])
const tip = ref()
const next = ref()
const frame = ref(null)
const position = ref(null)
const clamp = (value, min, max) => Math.max(min, Math.min(value, max))
const px = n => Math.round(n) + 'px'
let raf = 0
let observed = null
const observer = new ResizeObserver(schedule)
// The mascot mounts after the first frame and may push the buttons down.
const navigation = new MutationObserver(schedule)
const offsets = new Map()
function target() {
  const { id, selector, tab, panel } = props.step
  const find = name => document.querySelector((panel === 'studio' ? '.tour-studio ' : '') + '[data-tour="' + name + '"]')
  if (id === 'preview') {
    // Pick a card already in view. Never navigate or scroll the gallery to fetch one.
    const top = document.querySelector('.main-head')?.getBoundingClientRect().bottom || 0
    const bottom = document.querySelector('.capsule')?.getBoundingClientRect().top || innerHeight
    for (const el of document.querySelectorAll(selector)) {
      const b = el.getBoundingClientRect()
      if (b.width && b.top >= top - 1 && b.bottom <= bottom + 6) return el
    }
  } else {
    const el = selector ? document.querySelector(selector) : find(id)
    if (el?.offsetWidth) return el
  }
  if (panel) return null
  if (tab) return document.querySelector('.set-nav')
  return find(id === 'import' ? 'library' : 'discover')
}

function place() {
  raf = 0
  if (!tip.value) return
  const el = target()
  if (observed !== el) {
    if (observed) observer.unobserve(observed)
    observed = el
    if (el) {
      observer.observe(el)
      const pane = el.closest('.sidebar, .gl-nav, .gl-tools, .set-nav, .tb-right, .tour-studio, .sources-modal, .theme-workshop')
      if (pane) {
        if (!offsets.has(pane)) offsets.set(pane, [pane.scrollLeft, pane.scrollTop])
        el.scrollIntoView({ block: 'nearest', inline: 'nearest', behavior: 'instant' })
      }
    }
  }
  const r = el?.getBoundingClientRect()
  const w = tip.value.offsetWidth, h = tip.value.offsetHeight
  const vw = window.innerWidth, vh = window.innerHeight
  const edge = 14, gap = 20
  let x = (vw-w)/2, y = (vh-h)/2, side = '', anchor = 0
  if (r && r.width && r.height && r.bottom > 0 && r.top < vh && r.left < vw && r.right > 0) {
    const l = Math.max(3, r.left-4), t = Math.max(3, r.top-4)
    const b = Math.min(vh-3, r.bottom+4), end = Math.min(vw-3, r.right+4)
    const cx = (l+end)/2, cy = (t+b)/2
    const room = { right: vw-end-w, left: l-w, bottom: vh-b-h, top: t-h }
    const order = el.closest('.titlebar,.capsule,[data-gl-nav="top"] .gl-nav') || r.width > vw/2
      ? ['bottom','top','right','left'] : ['right','left','bottom','top']
    side = order.find(s => room[s] >= edge + gap)
    if (side === 'right' || side === 'left') {
      x = side === 'right' ? end + gap : l - w - gap
      y = clamp(cy-h/2, edge, vh-h-edge)
      anchor = clamp(cy-y, 23, h-23)
    } else if (side) {
      y = side === 'bottom' ? b + gap : t - h - gap
      x = clamp(cx-w/2, edge, vw-w-edge)
      anchor = clamp(cx-x, 23, w-23)
    }
    frame.value = side ? { left:px(l), top:px(t), width:px(end-l), height:px(b-t) } : null
  } else frame.value = null
  position.value = { side, style:{ left:px(x), top:px(y), '--anchor':px(anchor) } }
}
function schedule() {
  if (!raf) raf = requestAnimationFrame(place)
}
function focusStep() {
  // Let Vue switch the settings pane first. Keep focus inside the native dialog.
  nextTick(() => {
    if (!tip.value) return
    next.value?.focus({ preventScroll:true })
    place()
  })
}
watch(() => props.index, focusStep, { flush:'post' })
onMounted(() => {
  observer.observe(tip.value)
  const shell = document.querySelector('.shell')
  if (shell) navigation.observe(shell, { childList:true, subtree:true })
  const sidebar = document.querySelector('.sidebar')
  if (sidebar) {
    observer.observe(sidebar)

  }
  window.addEventListener('resize', schedule)
  document.addEventListener('scroll', schedule, true)
  document.addEventListener('transitionend', schedule)
  document.addEventListener('load', schedule, true)
  document.addEventListener('animationend', schedule)
  focusStep()
})
onBeforeUnmount(() => {
  observer.disconnect()
  navigation.disconnect()
  cancelAnimationFrame(raf)
  window.removeEventListener('resize', schedule)
  document.removeEventListener('scroll', schedule, true)
  document.removeEventListener('transitionend', schedule)
  document.removeEventListener('load', schedule, true)
  document.removeEventListener('animationend', schedule)
  for (const [el,[x,y]] of offsets) if (el.isConnected) el.scrollTo(x,y)
})
</script>

<template>
  <div class="tour-stage" :class="{ shaded: !frame }" @keydown.stop
    @keydown.right.prevent="emit('next')" @keydown.left.prevent="index && emit('back')">
    <div v-if="frame" class="tour-ring" aria-hidden="true" :style="frame"></div>
    <section ref="tip" class="tour-tip" :data-side="position?.side" :data-step="step.id"
      :style="position?.style" :class="{ ready:position }">
      <div class="tour-copy" aria-live="polite" aria-atomic="true">
        <div class="tour-meta">
          <Paw aria-hidden="true"/>
          <label class="tour-chapter" title="跳转教程章节">
            <span>{{ step.group }}</span><ChevronDownOutline aria-hidden="true"/>
            <select aria-label="跳转教程章节" :value="step.group" @keydown.stop @change="emit('jump', $event.target.value)">
              <option v-for="chapter in chapters" :key="chapter" :value="chapter">{{ chapter }}</option>
            </select>
          </label>
          <span class="tour-count"><strong>{{ index+1 }}</strong> / {{ total }}</span>
        </div>
        <div class="tour-track" aria-hidden="true"><i :style="{width: (index+1)/total*100+'%'}"/></div>
        <h2 id="first-title">{{ step.title }}</h2>
        <p>{{ step.text }}</p>
      </div>
      <footer>
        <button type="button" class="tour-skip" @click="emit('skip')">跳过介绍</button>
        <button type="button" v-if="index" class="tour-back" @click="emit('back')">上一步</button>
        <button type="button" ref="next" autofocus class="tour-next" @click="emit('next')">
          {{ index+1 === total ? '进入预设置' : '下一步' }}<ArrowForwardOutline aria-hidden="true"/>
        </button>
      </footer>
    </section>
  </div>
</template>

<style scoped>
:global(.shell.touring > .sidebar) {
  overflow-x: hidden !important;
  overflow-y: auto !important;
  scrollbar-width: none;
}
:global(.shell.touring > .sidebar .nav-item) { flex-shrink: 0; scroll-margin: 7px; }
.tour-stage {
  --veil: rgba(16, 19, 29, .59);
  width: 100%; height: 100%; position: relative; isolation: isolate;
}
.tour-stage.shaded { background: var(--veil); }
.tour-ring {
  position: absolute; box-sizing: border-box; border-radius: 14px; pointer-events: none;
  box-shadow: 0 0 0 2px #fff7e5, 0 0 0 5px #ff9c43, 0 0 0 100vmax var(--veil);
}
.tour-tip {
  position: absolute; width: min(374px, calc(100% - 28px)); box-sizing: border-box;
  padding: 21px 23px 19px; border-radius: 21px; background: var(--paper); color: var(--copy);
  box-shadow: 0 14px 52px #08091238, 0 2px 10px #08091230;
}
.tour-tip:not(.ready) { opacity: 0; }
.tour-tip[data-side]::before {
  content: ""; width: 16px; height: 16px; position: absolute; background: var(--paper); transform:rotate(45deg); border-radius: 3px;
}
.tour-tip[data-side=""]::before { display:none }
.tour-tip[data-side="right"]::before { left:-7px; top:calc(var(--anchor) - 8px) }
.tour-tip[data-side="left"]::before { right:-7px; top:calc(var(--anchor) - 8px) }
.tour-tip[data-side="bottom"]::before { top:-7px; left:calc(var(--anchor) - 8px) }
.tour-tip[data-side="top"]::before { bottom:-7px; left:calc(var(--anchor) - 8px) }
.tour-meta, footer { display:flex; align-items:center; gap: 9px }
.tour-meta { color:var(--warm); font-size:13px; font-weight:650; line-height:1.35 }
.tour-meta svg { width:17px; height:17px }
.tour-chapter { display:inline-flex; align-items:center; gap:5px; position:relative; color:var(--warm) }
.tour-chapter svg { width:14px; height:14px }
.tour-chapter:focus-within { outline:2px solid var(--warm); outline-offset:3px; border-radius:4px }
.tour-chapter select { position:absolute; inset:0; width:100%; height:100%; opacity:0; cursor:pointer; font:inherit }
.tour-count { margin-left:auto; font-size:13px; color:var(--muted); font-weight:500; font-variant-numeric:tabular-nums }
.tour-count strong { color:var(--copy); font-weight:700 }
.tour-track { margin:11px 0 16px; background:var(--edge); height:4px; border-radius:10px; overflow:hidden }
.tour-track i { display:block; height:100%; border-radius:inherit; background:var(--warm); transition:width .18s ease }
.tour-copy h2 { font-size:22px; line-height:1.4; font-weight:700; margin:0 0 7px }
.tour-copy p { font-size:14px; margin:0; line-height:1.78; color:var(--muted); text-wrap:pretty }
.tour-tip footer { margin-top:19px }
.tour-tip footer button { white-space:nowrap; font-size:14px; min-height:39px; line-height:1.35; padding:8px 14px; border-radius:12px }
.tour-tip footer .tour-skip { padding-inline:0; font-weight:500; color:var(--muted); margin-right:auto; border:0; background:none; box-shadow:none }
.tour-tip footer .tour-skip:hover { text-decoration:underline; color:var(--copy) }
.tour-tip footer .tour-next { background:#b8460d; color:white; border-color:transparent }
.tour-tip footer .tour-next:focus-visible { outline-color:var(--warm) }
.tour-next svg { width:17px; height:17px }
@media (max-width:390px), (max-height:470px) {
  .tour-tip { padding:15px }
  .tour-tip footer button { padding-inline:9px; font-size:13px }
  .tour-tip footer { gap:6px; margin-top:12px }
}
@media (prefers-reduced-motion:reduce) { .tour-track i { transition:none } }
</style>
