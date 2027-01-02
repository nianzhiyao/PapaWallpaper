<script setup>
import { computed, nextTick, onBeforeUnmount, onMounted, ref, watch } from 'vue'
import { ChevronDownOutline } from '@vicons/ionicons5'

const props = defineProps({
  modelValue: { type: [String, Number, Boolean], default: '' },
  options: { type: Array, default: () => [] },
  placeholder: { type: String, default: '请选择' },
  disabled: Boolean,
  width: { type: String, default: '' },
  size: { type: String, default: 'md' }
})
const emit = defineEmits(['update:modelValue', 'change'])

const open = ref(false)
const activeIndex = ref(-1)
const trigger = ref(null)
const menu = ref(null)
const menuStyle = ref({})

const opts = computed(() => props.options.map((o) => (
  o && typeof o === 'object'
    ? { label: o.label ?? String(o.value), value: o.value, desc: o.desc || '', disabled: !!o.disabled }
    : { label: String(o), value: o, desc: '', disabled: false }
)))
const current = computed(() => opts.value.find((o) => o.value === props.modelValue))
const label = computed(() => current.value ? current.value.label : props.placeholder)

function place() {
  const el = trigger.value
  if (!el) return
  const r = el.getBoundingClientRect()
  const width = Math.max(132, r.width)
  const wanted = Math.min(320, Math.max(42, opts.value.length * 38 + 14))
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
  if (props.disabled) return
  open.value = !open.value
  if (open.value) {
    activeIndex.value = Math.max(0, opts.value.findIndex((o) => o.value === props.modelValue))
    nextTick(place)
  }
}
function choose(o) {
  if (!o || o.disabled) return
  emit('update:modelValue', o.value)
  emit('change', o.value)
  open.value = false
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
    activeIndex.value = Math.min(opts.value.length - 1, activeIndex.value + 1)
    nextTick(() => {
      const item = menu.value && menu.value.querySelectorAll('.gs-option')[activeIndex.value]
      if (item && item.scrollIntoView) item.scrollIntoView({ block: 'nearest' })
    })
  } else if (e.key === 'ArrowUp') {
    e.preventDefault()
    activeIndex.value = Math.max(0, activeIndex.value - 1)
    nextTick(() => {
      const item = menu.value && menu.value.querySelectorAll('.gs-option')[activeIndex.value]
      if (item && item.scrollIntoView) item.scrollIntoView({ block: 'nearest' })
    })
  } else if (e.key === 'Enter') {
    e.preventDefault()
    choose(opts.value[activeIndex.value])
  } else if (e.key === 'Tab') {
    open.value = false
  }
}
function onDoc(e) {
  if (!open.value) return
  if (trigger.value && trigger.value.contains(e.target)) return
  if (e.target && e.target.closest && e.target.closest('.glass-select-menu')) return
  open.value = false
}
function onViewport() {
  if (open.value) place()
}
watch(() => props.disabled, (v) => { if (v) open.value = false })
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
  <div class="glass-select" :class="[`size-${size}`, { open }]" :style="width ? { width } : null">
    <button
      ref="trigger"
      type="button"
      class="select-trigger"
      :disabled="disabled"
      :aria-expanded="open"
      aria-haspopup="listbox"
      @click="toggle"
      @keydown="onKey"
    >
      <span class="select-value" :class="{ placeholder: !current }">{{ label }}</span>
      <ChevronDownOutline class="ico chevron" />
    </button>
    <Teleport to="body">
      <Transition name="gs-pop">
        <div v-if="open" ref="menu" class="glass-select-menu" :style="menuStyle" role="listbox">
          <button
            v-for="(o, i) in opts"
            :key="String(o.value)"
            type="button"
            class="gs-option"
            :class="{ on: o.value === modelValue, active: i === activeIndex, disabled: o.disabled }"
            :disabled="o.disabled"
            role="option"
            :aria-selected="o.value === modelValue"
            @mouseenter="activeIndex = i"
            @click="choose(o)"
          >
            <span class="gs-label">{{ o.label }}</span>
            <span v-if="o.desc" class="gs-desc">{{ o.desc }}</span>
          </button>
        </div>
      </Transition>
    </Teleport>
  </div>
</template>
