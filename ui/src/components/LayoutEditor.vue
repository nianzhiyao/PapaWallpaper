<script setup>
import {computed,ref,watch} from 'vue'
import {prepareGalleryLayout} from '../gallery-layout/index.js'
const props=defineProps({base:{type:Object,required:true}})
const emit=defineEmits(['apply','cancel','export'])
const copy=v=>JSON.parse(JSON.stringify(v)),draft=ref(copy(props.base))
if(!draft.value.id.startsWith('custom-')){draft.value.id='custom-'+Date.now().toString(36);draft.value.name=(draft.value.name+' · 自定义').slice(0,40)}
const originalTokens=props.base.tokens?copy(props.base.tokens):null
const vk=ref('discover'),pk=ref('wide'),dk=ref('settings'),error=ref('')
const views=[['discover','探索'],['favorites','收藏'],['library','本地库'],['creator','创造模式']]
const profiles=[['wide','宽屏'],['medium','中屏'],['compact','窄屏']]
const families=[['settings','偏好设置'],['appearance','主题工坊'],['detail','壁纸详情'],['sources','壁纸源'],['rules','应用规则'],['playlist','播放列表'],['diagnostics','引擎诊断'],['topo','多屏拓扑'],['themeBuilder','自定义皮肤编辑']]
const densities=[['compact','紧凑'],['comfortable','舒适'],['spacious','宽松']]
const view=computed(()=>draft.value.layout.views[vk.value]),profile=computed(()=>view.value.profiles[pk.value])
const creator=computed(()=>draft.value.layout.creator),dialog=computed(()=>draft.value.layout.dialogs[dk.value])
const navs=computed(()=>pk.value==='compact'?[['top','顶部'],['bottom','底部']]:[['top','顶部'],['left','左侧展开'],['rail','左侧窄栏']])
const sides=computed(()=>pk.value==='compact'?[['none','折叠']]:[['none','折叠'],['left','左侧'],['right','右侧']])
const search=computed(()=>[['header','标题栏'],['inline','页内'],...(profile.value.sidebar!=='none'?[['sidebar','侧栏']]:[])])
watch(()=>profile.value.sidebar,()=>{if(profile.value.sidebar==='none'&&profile.value.search==='sidebar')profile.value.search='inline'})
const inherited=computed({get:()=>!draft.value.tokens,set:v=>{draft.value.tokens=v?null:originalTokens?copy(originalTokens):null}})
function submit(mode){error.value='';try{emit(mode,prepareGalleryLayout(JSON.stringify(draft.value)))}catch(e){error.value=String(e.message||e).slice(0,160)}}
</script>
<template>
<section class="gl-editor" aria-label="可视化V2布局编辑" data-gl-editor>
 <div class="gl-editor-title"><div><strong>可视化布局编辑</strong><small>仅编辑草稿，应用前不改变当前布局</small></div><button class="btn sm ghost" type="button" @click="emit('cancel')">取消</button></div>
 <div class="gl-editor-fields">
  <label>布局名称<input class="text-input" v-model="draft.name" maxlength="40" data-gl-edit-name/></label>
  <label class="gl-editor-check"><input type="checkbox" v-model="inherited" :disabled="!originalTokens && inherited"/>沿用原皮肤配色（不覆盖颜色令牌）</label>
 </div>
 <section class="gl-editor-group"><div class="gl-editor-sub">主视图 · 独立配置</div><div class="gl-editor-fields">
  <label>页面<select class="text-input" v-model="vk" data-gl-edit-view><option v-for="[v,t] in views" :key="v" :value="v">{{t}}</option></select></label>
  <label>断点<select class="text-input" v-model="pk" data-gl-edit-profile><option v-for="[v,t] in profiles" :key="v" :value="v">{{t}}</option></select></label>
  <label>主导航<select class="text-input" v-model="profile.nav" data-gl-edit-nav><option v-for="[v,t] in navs" :key="v" :value="v">{{t}}</option></select></label>
  <label>辅助侧栏<select class="text-input" v-model="profile.sidebar" data-gl-edit-sidebar><option v-for="[v,t] in sides" :key="v" :value="v">{{t}}</option></select></label>
  <label v-if="vk!=='creator'">搜索位置<select class="text-input" v-model="profile.search" data-gl-edit-search><option v-for="[v,t] in search" :key="v" :value="v">{{t}}</option></select></label>
  <label v-if="vk!=='creator'">每行卡片<input class="text-input" type="number" min="1" :max="pk==='compact'?2:pk==='medium'?4:6" v-model.number="profile.columns" data-gl-edit-columns/></label>
  <label v-if="vk!=='creator'">卡片样式<select class="text-input" v-model="view.cards.variant" data-gl-edit-card><option value="overlay">覆层</option><option value="compact">紧凑信息</option><option value="editorial">编辑大卡</option></select></label>
  <label>密度<select class="text-input" v-model="view.density" data-gl-edit-density><option v-for="[v,t] in densities" :key="v" :value="v">{{t}}</option></select></label>
  <label v-if="vk==='discover'">轮播高度<input class="text-input" type="number" :min="pk==='compact'?160:180" :max="pk==='compact'?300:pk==='medium'?380:460" v-model.number="profile.heroHeight" data-gl-edit-hero/></label>
  <label v-if="vk!=='creator'">卡片间距<input class="text-input" type="number" min="8" max="30" v-model.number="view.cards.gap" data-gl-edit-gap/></label>
 </div><small v-if="vk==='creator'">创造模式内部搜索和卡片由下方创造工坊专用设置控制。</small></section>
 <section class="gl-editor-group"><div class="gl-editor-sub">创造工坊 · 四子页</div><div class="gl-editor-fields">
  <label>预览方向<select class="text-input" v-model="creator.preview" data-gl-edit-creator-preview><option value="left">左预览</option><option value="right">右预览</option><option value="stacked">上下</option></select></label>
  <label>检查器宽度<input class="text-input" type="number" min="280" max="460" v-model.number="creator.inspectorWidth" data-gl-edit-creator-width/></label>
  <label>舞台工具条<select class="text-input" v-model="creator.toolbar" data-gl-edit-creator-toolbar><option value="top">顶部</option><option value="bottom">底部</option></select></label>
  <label>密度<select class="text-input" v-model="creator.density"><option v-for="[v,t] in densities" :key="v" :value="v">{{t}}</option></select></label>
  <label>库布局<select class="text-input" v-model="creator.libraryCards" data-gl-edit-creator-cards><option value="grid">网格</option><option value="list">列表</option></select></label>
  <label>库列数<input class="text-input" type="number" min="2" max="5" v-model.number="creator.libraryColumns"/></label>
  <label>库搜索<select class="text-input" v-model="creator.search"><option value="header">顶部</option><option value="inline">页内</option></select></label>
 </div></section>
 <section class="gl-editor-group"><div class="gl-editor-sub">对话框 · 族配置</div><div class="gl-editor-fields">
  <label>对话框<select class="text-input" v-model="dk" data-gl-edit-dialog><option v-for="[v,t] in families" :key="v" :value="v">{{t}}</option></select></label>
  <label>导航/面板方向<select class="text-input" v-model="dialog.navigation" data-gl-edit-dialog-nav><option value="left">左</option><option value="right">右</option><option value="top">顶部</option></select></label>
  <label>内部结构<select class="text-input" v-model="dialog.panel" data-gl-edit-dialog-panel><option value="stacked">上下</option><option value="split">分栏</option></select></label>
  <label>目标宽度<input class="text-input" type="number" min="480" max="1320" v-model.number="dialog.width" data-gl-edit-dialog-width/></label>
  <label>密度<select class="text-input" v-model="dialog.density" data-gl-edit-dialog-density><option v-for="[v,t] in densities" :key="v" :value="v">{{t}}</option></select></label>
 </div><small>不含导航的对话框仅调整其现有内容；关闭、授权和操作按钮不可被配置隐藏。</small></section>
 <div v-if="error" class="gl-import-status" data-error="true" role="status">{{error}}</div>
 <div class="gl-workshop-actions"><button class="btn sm primary" type="button" data-gl-edit-apply @click="submit('apply')">校验并应用</button><button class="btn sm" type="button" @click="submit('export')">导出草稿 JSON</button><button class="btn sm ghost" type="button" @click="emit('cancel')">放弃草稿</button></div>
</section>
</template>
