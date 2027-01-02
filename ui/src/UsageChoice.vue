<script setup>
import { StatsChartOutline } from '@vicons/ionicons5'
defineProps({enabled:Boolean,compact:Boolean})
defineEmits(['change'])
</script>
<template>
  <button class="usage-choice" role="switch" :aria-checked="enabled" :title="compact ? '统计活跃量，完全自愿。不会发送壁纸、账号或硬件信息。' : undefined" aria-label="参与使用统计" @click="$emit('change',!enabled)">
    <StatsChartOutline/>
    <span><b>参与使用统计</b><small v-if="compact">自愿开启。每天运行或换版时，只发送随机安装编号和版本号。</small><small v-else>自愿开启。每天运行时和换版后发送随机安装编号、版本号，用于统计活跃量。不会发送壁纸、账号或硬件信息。</small></span>
    <span class="switch" :class="{on:enabled}" aria-hidden="true"></span>
  </button>
</template>
<style scoped>
button.usage-choice {
  width:100%;display:flex;align-items:center;text-align:left;gap:9px;cursor:pointer;font:inherit;
  background:none;color:var(--text);padding:11px 15px;border:0;border-bottom:1px solid var(--edge,var(--line));border-radius:0
}
.usage-choice svg{width:16px;height:16px;flex-shrink:0;color:var(--sub)}
.usage-choice b{font-size:12px;line-height:1.4}
.usage-choice small{display:block;font-size:11.5px;line-height:1.6;margin-top:2px;color:var(--ink,var(--sub));text-wrap:pretty}
.usage-choice .switch{pointer-events:none;flex-shrink:0;margin-left:auto}
.wn-body button.usage-choice{margin-top:12px;border-radius:12px;border:1px solid var(--line);background:var(--panel-2)}
</style>
