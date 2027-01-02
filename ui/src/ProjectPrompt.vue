<script setup>
import { onMounted, onBeforeUnmount, ref } from 'vue'
import { CloseOutline } from '@vicons/ionicons5'
defineProps({ titleId:String, label:String, guide:Boolean, tour:Boolean })
defineEmits(['dismiss'])
const box = ref()
onMounted(() => box.value.showModal())
onBeforeUnmount(() => box.value?.close())
</script>

<template>
  <Teleport to="body">
    <dialog ref="box" class="papa-prompt" :class="{ guide, tour }" :aria-labelledby="titleId"
      @cancel.prevent="$emit('dismiss')" @click.self="$emit('dismiss')">
      <div class="prompt-body">
        <button type="button" v-if="!guide" class="prompt-close" :aria-label="label" @click="$emit('dismiss')">
          <CloseOutline/>
        </button>
        <slot/>
      </div>
    </dialog>
  </Teleport>
</template>

<style scoped>
dialog.papa-prompt {
  --paper:#fffefa;--copy:#44322b;--muted:#76625a;--edge:#eae1d8;--surface:#faf5ef;
  --start:#ffefd3;--end:#ffe4ea;--warm:#a34828;--yes:#1769ae;--wash:#eff7ff;
  --green:#06734b;--blue:#1065b6;--mint:#e8f8ef;
  border:0;box-sizing:border-box;margin:auto;background:var(--paper);color:var(--copy);padding:0;
  width:min(452px,calc(100vw - 36px));max-height:calc(100dvh - 40px);max-width:none;
  border-radius:23px;box-shadow:0 22px 76px #14152338,0 4px 14px #111a2917;
  text-align:left;overflow:auto;overscroll-behavior:contain;scrollbar-width:thin;
  font-size:14px;line-height:1.7;font-family:inherit;
}
dialog.papa-prompt.guide{width:min(524px,calc(100vw - 36px))}
html[data-theme="dark"] dialog.papa-prompt {
  --paper:#1c2330;--copy:#f5f4f1;--muted:#c0c8d6;--edge:#394253;--surface:#28313e;
  --start:#513c33;--end:#392b3a;--warm:#ffd097;--yes:#a3d6ff;--wash:#203b57;
  --green:#93e9c1;--blue:#a3d6ff;--mint:#1b4038;
}
dialog.papa-prompt::backdrop{background:rgba(13,23,40,.46)}
/* Native modal focus/inert handling also protects the cutout from clicks. */
dialog.papa-prompt.guide.tour{
  position:fixed;inset:0;margin:0;max-height:none;width:100%;height:100%;overflow:hidden;
  border-radius:0;background:transparent;box-shadow:none;
}
dialog.papa-prompt.tour::backdrop{background:transparent}
.tour .prompt-body{height:100%}
.prompt-body{position:relative;overflow-wrap:anywhere}
.prompt-body :deep(button) {
  cursor:pointer;display:inline-flex;align-items:center;justify-content:center;gap:7px;
  min-height:42px;font:inherit;font-weight:600;padding:7px 14px;color:var(--copy);
  background:var(--paper);border:1px solid var(--edge);border-radius:13px;
}
.prompt-body :deep(button:focus-visible){outline:2px solid var(--yes);outline-offset:2px}
.prompt-body :deep(button:hover){filter:brightness(.96);box-shadow:0 2px 8px #15263e12}
.prompt-body button.prompt-close {
  position:absolute;z-index:1;right:15px;top:15px;min-height:30px;width:30px;height:30px;
  border-radius:50%;padding:0;border:0;background:color-mix(in srgb,var(--paper) 88%,transparent)
}
.prompt-close svg{width:18px;height:18px}
.prompt-body :deep(h2){margin:0;font-size:21px;line-height:1.4;letter-spacing:.02em;font-weight:700;color:inherit}
.prompt-body :deep(p){margin:0 0 11px}
.prompt-body :deep(.choice-row){display:flex;align-items:stretch;gap:12px;flex-wrap:wrap}
.prompt-body :deep(.choice-row button){flex:1 1 120px}
</style>
