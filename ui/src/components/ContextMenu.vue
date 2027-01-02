<script setup>
import { nextTick, onBeforeUnmount, onMounted, ref, watch } from 'vue'

const props = defineProps({
  open: Boolean,
  layoutMode: { type: String, default: '' },
  layoutTokens: { type: Object, default: null },
  layoutAlign: { type: String, default: '' },
  x: { type: Number, default: 0 },
  y: { type: Number, default: 0 },
  items: { type: Array, default: () => [] }
})
const emit = defineEmits(['close', 'select'])

const root = ref(null)
const left = ref(props.x)
const top = ref(props.y)

function place() {
  const el = root.value
  if (!el) return
  const r = el.getBoundingClientRect()
  if(props.layoutMode==='sheet'){
    left.value = Math.max(8,(window.innerWidth-r.width)/2)
    top.value = Math.max(8,window.innerHeight-r.height-12)
  }else{
    const x=props.layoutAlign==='right'?props.x-r.width:props.x
    left.value = Math.max(8, Math.min(x, window.innerWidth - r.width - 8))
    top.value = Math.max(8, Math.min(props.y, window.innerHeight - r.height - 8))
  }
}
function close() { emit('close') }
function pick(it) {
  if (!it || it.disabled) return
  emit('select', it)
  emit('close')
}
function onDoc(e) {
  if (!props.open) return
  if (root.value && root.value.contains(e.target)) return
  close()
}
function onKey(e) { if (props.open && e.key === 'Escape') close() }
watch(() => props.open, (v) => { if (v) nextTick(place) })
watch(() => [props.x, props.y], () => { if (props.open) nextTick(place) })
onMounted(() => {
  document.addEventListener('mousedown', onDoc)
  document.addEventListener('keydown', onKey)
  window.addEventListener('resize', place)
  window.addEventListener('blur', close)
})
onBeforeUnmount(() => {
  document.removeEventListener('mousedown', onDoc)
  document.removeEventListener('keydown', onKey)
  window.removeEventListener('resize', place)
  window.removeEventListener('blur', close)
})
</script>

<template>
  <Teleport to="body">
    <Transition name="ctx-pop">
      <div
        v-if="open"
        ref="root"
        class="ctx-menu"
        :data-gl-menu="layoutMode || undefined"
        :style="[layoutTokens,{ left: left + 'px', top: top + 'px' }]"
        @contextmenu.prevent
        @mousedown.stop
      >
        <template v-for="(it, i) in items" :key="it.key || i">
          <div v-if="it.divider" class="ctx-divider"></div>
          <button
            v-else
            type="button"
            class="ctx-item"
            :class="{ danger: it.danger, disabled: it.disabled }"
            :disabled="it.disabled"
            @click="pick(it)"
          >
            <span class="ctx-dot"></span>
            <span>{{ it.label }}</span>
          </button>
        </template>
      </div>
    </Transition>
  </Teleport>
</template>
