<script setup>
import { computed, ref } from 'vue'
import LayoutEditor from './LayoutEditor.vue'
import { layoutPresets,prepareGalleryLayout,validator } from '../gallery-layout/index.js'
const props=defineProps({selected:{type:Object,default:null}})
const emit=defineEmits(['choose'])
const file=ref(null),status=ref(''),error=ref(false),editorOpen=ref(false)
const selectedPreset=computed(()=>props.selected?layoutPresets.find(x=>JSON.stringify(x)===JSON.stringify(props.selected))?.id:null)
const v2Presets=layoutPresets.filter(x=>x.version===2)
const v1Presets=layoutPresets.filter(x=>x.version===1)
function select(doc){
  error.value=false;status.value='';editorOpen.value=false
  emit('choose',doc)
}
async function importFile(e){
  const item=e.target.files?.[0];e.target.value=''
  if(!item)return
  try{
    if(item.size>validator.maxBytes)throw new Error('布局文件不能超过 64 KiB')
    const doc=prepareGalleryLayout(await item.text())
    select(doc)
    status.value='已校验'+(doc.version===2?'全界面':'探索')+'声明式布局：'+doc.name
  } catch(ex){error.value=true;status.value='导入拒绝：'+String(ex.message||ex).slice(0,160)}
}
function exportFile(doc){
  if(!doc)return
  const checked=validator.validateLayout(doc)
  const v=new Blob([JSON.stringify(checked,null,2)],{type:'application/json'})
  const url=URL.createObjectURL(v),a=document.createElement('a')
  a.href=url;a.download=checked.id+'.ccwall-layout.json';document.body.append(a);a.click();a.remove()
  setTimeout(()=>URL.revokeObjectURL(url),1000)
}
</script>
<template>
  <section class="gallery-layout-workshop" aria-label="界面布局">
    <p class="gl-workshop-intro">V2 全界面布局独立配置探索、收藏、本地库、创造模式和主要对话框；V1 仍只改变探索画廊。与原皮肤、桌面壁纸和系统设置独立，不执行文件内的 HTML、CSS 或 JavaScript。</p>
    <div class="gl-version-heading"><strong>全界面布局</strong><span>ccwall-layout/v2</span></div>
    <div class="gl-presets">
      <button type="button" class="gl-preset" :class="{active:!selected}" data-gl-select="classic" @click="select(null)">
        <span class="gl-mini classic"><i/><b/><em/><em/><em/></span>
        <strong>经典布局</strong><small>保留现有皮肤与全部设置</small>
      </button>
      <button v-for="doc in v2Presets" :key="doc.id" type="button" class="gl-preset" :class="{active:selectedPreset===doc.id}" :data-gl-select="doc.id" @click="select(doc)">
        <span class="gl-mini" :class="doc.id.slice(0,-3)" :style="{'--gl-mini-bg':doc.tokens.colors.background,'--gl-mini-panel':doc.tokens.colors.surface,'--gl-mini-accent':doc.tokens.colors.accent}"><i/><b/><em/><em/><em/></span>
        <strong>{{doc.name}}</strong><small>{{doc.description}}</small>
      </button>
    </div>
    <div class="gl-version-heading"><strong>探索单页布局</strong><span>ccwall-layout/v1 · 兼容017</span></div>
    <div class="gl-presets gl-presets-v1">
      <button v-for="doc in v1Presets" :key="doc.id" type="button" class="gl-preset" :class="{active:selectedPreset===doc.id}" :data-gl-select="doc.id" @click="select(doc)">
        <span class="gl-mini" :class="doc.id" :style="{'--gl-mini-bg':doc.tokens.colors.background,'--gl-mini-panel':doc.tokens.colors.surface,'--gl-mini-accent':doc.tokens.colors.accent}"><i/><b/><em/><em/><em/></span>
        <strong>{{doc.name}}</strong><small>{{doc.description}}</small>
      </button>
    </div>
    <div v-if="selected&&!selectedPreset" class="gl-imported">已选择导入布局（V{{selected.version}}）：<b>{{selected.name}}</b></div>
    <LayoutEditor v-if="editorOpen" :base="selected?.version===2?selected:v2Presets[0]" @apply="select" @cancel="editorOpen=false" @export="exportFile"/>
    <div class="gl-workshop-actions">
      <button class="btn sm primary" type="button" data-gl-edit-open @click="editorOpen=!editorOpen">可视化自定义 V2</button>
      <button class="btn sm" type="button" @click="file.click()">导入布局 JSON</button>
      <input type="file" hidden ref="file" data-gl-import accept=".json,application/json" @change="importFile"/>
      <button class="btn sm" type="button" :disabled="!selected" @click="exportFile(selected)">导出当前布局</button>
      <button class="btn sm ghost" type="button" @click="exportFile(v2Presets[0])">下载 V2 协议模板</button>
      <button class="btn sm ghost" type="button" @click="exportFile(v1Presets[0])">V1 模板</button>
      <button class="btn sm ghost" type="button" @click="select(null)">恢复经典布局</button>
    </div>
    <div class="gl-import-status" role="status" :data-error="error" v-if="status">{{status}}</div>
    <small>本地 JSON ≤64 KiB · 仅可信组件布局/令牌。原首页区块和菜单动作清单保留为协议字段；实际分页、菜单动作、确认和授权永远由软件决定，不可隐藏或改写。</small>
  </section>
</template>
