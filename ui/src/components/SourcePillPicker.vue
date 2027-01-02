<script setup>
import { computed, nextTick, onBeforeUnmount, onMounted, ref } from 'vue'
import { CheckmarkOutline, ChevronDownOutline, GlobeOutline, SettingsOutline } from '@vicons/ionicons5'

const props = defineProps({
  modelValue: { type: String, default: 'wallhaven' },
  options: { type: Array, default: () => [] },
  statText: { type: String, default: '' },
  fullTip: { type: String, default: '' }
})
const emit = defineEmits(['update:modelValue', 'manage'])

const open = ref(false)
const activeIndex = ref(-1)
const trigger = ref(null)
const menu = ref(null)
const menuStyle = ref({})

const current = computed(() => props.options.find((o) => o.value === props.modelValue) || props.options[0] || { label: 'Wallhaven 4K', value: 'wallhaven' })

function place() {
  const el = trigger.value
  if (!el) return
  const r = el.getBoundingClientRect()
  // Let the selected original source and its offline hint fit on the same line.
  const width = Math.min(window.innerWidth - 16, Math.max(276, Math.min(316, r.width + 96)))
  const wanted = Math.min(340, Math.max(88, (props.options.length + 1) * 38 + 26))
  let top = r.bottom + 6
  if (top + wanted > window.innerHeight - 8) top = Math.max(8, r.top - wanted - 6)
  menuStyle.value = {
    left: Math.max(8, Math.min(r.left, window.innerWidth - width - 8)) + 'px',
    top: top + 'px',
    width: width + 'px',
    maxHeight: wanted + 'px'
  }
}

function toggle() {
  open.value = !open.value
  if (open.value) {
    activeIndex.value = Math.max(0, props.options.findIndex((o) => o.value === props.modelValue))
    nextTick(place)
  }
}

function onKey(e) {
  if (e.key === 'Escape') { open.value = false; return }
  if (!open.value) {
    if (e.key === 'ArrowDown' || e.key === 'ArrowUp' || e.key === 'Enter' || e.key === ' ') {
      e.preventDefault()
      toggle()
    }
    return
  }
  if (e.key === 'ArrowDown') {
    e.preventDefault()
    activeIndex.value = Math.min(props.options.length - 1, activeIndex.value + 1)
    nextTick(() => {
      const el = menu.value && menu.value.querySelectorAll('.gs-option')[activeIndex.value]
      if (el && el.scrollIntoView) el.scrollIntoView({ block: 'nearest' })
    })
  } else if (e.key === 'ArrowUp') {
    e.preventDefault()
    activeIndex.value = Math.max(0, activeIndex.value - 1)
    nextTick(() => {
      const el = menu.value && menu.value.querySelectorAll('.gs-option')[activeIndex.value]
      if (el && el.scrollIntoView) el.scrollIntoView({ block: 'nearest' })
    })
  } else if (e.key === 'Enter') {
    e.preventDefault()
    const picked = props.options[activeIndex.value]
    if (picked) choose(picked.value)
  } else if (e.key === 'Tab') {
    open.value = false
  }
}

function choose(val) {
  open.value = false
  if (val !== props.modelValue) emit('update:modelValue', val)
}

function openManage() {
  open.value = false
  emit('manage')
}

function onDoc(e) {
  if (!open.value) return
  if (trigger.value && trigger.value.contains(e.target)) return
  if (menu.value && menu.value.contains(e.target)) return
  open.value = false
}

function onViewport() {
  if (open.value) place()
}

onMounted(() => {
  document.addEventListener('mousedown', onDoc)
  window.addEventListener('resize', onViewport)
  window.addEventListener('scroll', onViewport, true)
})
onBeforeUnmount(() => {
  document.removeEventListener('mousedown', onDoc)
  window.removeEventListener('resize', onViewport)
  window.removeEventListener('scroll', onViewport, true)
})
</script>

<template>
  <div class="source-pill-wrap" :class="{ open }">
    <button
      ref="trigger"
      type="button"
      class="source-pill-trigger"
      :title="fullTip || `${current.label}${statText ? ' · ' + statText : ''}`"
      :aria-expanded="open"
      aria-haspopup="listbox"
      @click="toggle"
      @keydown="onKey"
    >
      <GlobeOutline class="ico sp-globe" />
      <span class="sp-name">{{ current.label }}</span>
      <span v-if="statText" class="sp-sep">·</span>
      <span v-if="statText" class="sp-count">{{ statText }}</span>
      <ChevronDownOutline class="ico sp-chev" />
    </button>
    <Teleport to="body">
      <Transition name="gs-pop">
        <div v-if="open" ref="menu" class="glass-select-menu source-pill-menu" :style="menuStyle" role="listbox">
          <button
            v-for="(o, i) in options"
            :key="String(o.value)"
            type="button"
            class="gs-option"
            :class="{ on: o.value === modelValue, active: i === activeIndex }"
            role="option"
            :aria-selected="o.value === modelValue"
            @mouseenter="activeIndex = i"
            @click="choose(o.value)"
          >
            <span class="gs-label">{{ o.label }}</span><small v-if="o.hint" style="white-space:nowrap;color:var(--sub)">{{ o.hint }}</small>
            <CheckmarkOutline v-if="o.value === modelValue" class="ico sp-check" />
          </button>
          <div class="sp-menu-div"></div>
          <button type="button" class="gs-option sp-manage-opt" @click="openManage">
            <SettingsOutline class="ico sp-manage-ico" />
            <span class="gs-label">管理 / 添加壁纸源…</span>
          </button>
        </div>
      </Transition>
    </Teleport>
  </div>
</template>
