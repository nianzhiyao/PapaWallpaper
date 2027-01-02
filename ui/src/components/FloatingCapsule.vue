<script setup>
import { computed } from 'vue'
import {
  ChevronForwardOutline, ContrastOutline, DesktopOutline, PauseOutline, PlayOutline,
  ReturnUpBackOutline, SparklesOutline, StopOutline, VideocamOutline, VolumeHighOutline, VolumeMuteOutline
} from '@vicons/ionicons5'
import { friendlyMediaTitle, thumbSrc } from '../media.js'
import SkinDecor from './SkinDecor.vue'

const props = defineProps({
  item: { type: Object, default: null },
  status: { type: String, default: '' },
  paused: Boolean,
  muted: Boolean,
  autoMuted: Boolean,
  canUndo: Boolean,
  volume: { type: Number, default: 0 },
  apply: { type: Object, default: null },
  skin: { type: String, default: 'obsidian' }
})
const emit = defineEmits(['open', 'toggle', 'next', 'mute', 'disable-automute', 'volume', 'topo', 'discover', 'stop', 'undo'])

const fillStyle = computed(() => {
  const p = Math.max(0, Math.min(100, Number(props.volume) || 0))
  return { '--fill': p + '%' }
})
const applying = computed(() => !!(props.apply && props.apply.active))
const isScene = computed(() => !!(props.item && props.item.kind === 'scene'))
const staticMode = computed(() => !!props.item && !props.item.isVideo && !isScene.value)
const capThumb = computed(() => thumbSrc(props.item))
const pct = computed(() => Math.max(0, Math.min(100, Number(props.apply && props.apply.percent) || 0)))
const title = computed(() => {
  const it = props.item
  if (!it) return '壁纸'
  return friendlyMediaTitle(it, -1)
})
</script>

<template>
  <div
    class="capsule"
    :class="{ empty: !item && !applying, applying, static: staticMode }"
    @contextmenu.prevent="canUndo && emit('undo')"
  >
    <SkinDecor :skin="skin" place="capsule" />
    <template v-if="applying">
      <div class="cap-apply">
        <div class="cap-apply-head">
          <span class="spinner"></span>
          <div class="cap-apply-meta">
            <b>{{ apply.title || '正在应用壁纸' }}</b>
            <span>{{ apply.stage || '正在准备' }}<template v-if="pct"> · {{ pct }}%</template></span>
          </div>
          <strong class="cap-apply-pct">{{ pct }}%</strong>
        </div>
        <div class="cap-apply-line"><i :style="{ width: pct + '%' }"></i></div>
      </div>
    </template>
    <template v-else-if="item">
      <div class="cap-thumb" title="打开详情" @click="emit('open', item)">
        <img v-if="capThumb" :src="capThumb" draggable="false" @error="$event.target.style.opacity = 0" />
        <div v-else class="cap-thumb-ph" :class="{ scene: isScene }">
          <SparklesOutline v-if="isScene" class="ico" />
          <VideocamOutline v-else class="ico" />
        </div>
      </div>
      <div class="cap-meta">
        <div class="cap-title" @click="emit('open', item)">{{ title }}</div>
        <div
          class="cap-sub"
          :class="{ 'is-automute': autoMuted }"
          :title="autoMuted ? '点击关闭其他音频自动静音，立即恢复声音' : status"
          @click="autoMuted && emit('disable-automute')"
        >{{ status }}</div>
      </div>
      <div v-if="!staticMode" class="wave" :class="{ paused, off: muted || autoMuted }"><i></i><i></i><i></i><i></i></div>
      <button v-if="!staticMode" class="cap-btn main" title="暂停 / 继续" @click="emit('toggle')">
        <PauseOutline v-if="!paused" class="ico" /><PlayOutline v-else class="ico" />
      </button>
      <button v-if="canUndo" class="cap-btn" title="回到上一张壁纸（也可右键胶囊）" @click="emit('undo')"><ReturnUpBackOutline class="ico" /></button>
      <button class="cap-btn" title="下一张" @click="emit('next')"><ChevronForwardOutline class="ico" /></button>
      <button
        v-if="!staticMode"
        class="cap-btn"
        :class="{ 'is-automute-btn': autoMuted }"
        :title="autoMuted ? '点击关闭其他音频自动静音，立即恢复声音' : (muted ? '取消静音' : '静音')"
        @click="autoMuted ? emit('disable-automute') : emit('mute')"
      >
        <VolumeHighOutline v-if="!muted && !autoMuted" class="ico" /><VolumeMuteOutline v-else class="ico" />
      </button>
      <input
        v-if="!staticMode"
        class="cap-vol"
        type="range"
        min="0"
        max="100"
        step="1"
        :value="volume"
        :style="fillStyle"
        @input="emit('volume', Number($event.target.value))"
      />
      <span class="cap-sep"></span>
      <button class="cap-btn" title="多显示器" @click="emit('topo')"><DesktopOutline class="ico" /></button>
      <button class="cap-btn" title="详情 / 实时调参" @click="emit('open', item)"><ContrastOutline class="ico" /></button>
      <button class="cap-btn cap-stop" title="停止当前壁纸" @click="emit('stop')"><StopOutline class="ico" /></button>
    </template>
    <div v-else class="cap-empty" @click="emit('discover')">
      <SparklesOutline class="ico" />
      <span>挑一张喜欢的壁纸，让桌面动起来</span>
    </div>
  </div>
</template>
