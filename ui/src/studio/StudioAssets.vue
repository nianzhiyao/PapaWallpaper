<script setup>
import { computed, ref } from 'vue'
import { CloudUploadOutline, CubeOutline, MusicalNotesOutline, CloseOutline, RefreshOutline } from '@vicons/ionicons5'
import { sizeText } from './assets.js'
const props=defineProps({studio:{type:Object,required:true},disabled:Boolean})
const {project,state,playback,command}=props.studio
const picking=ref(null),hover=ref(false)
const total=computed(()=>project.files.reduce((sum,f)=>sum+f.size,0))
const model=computed(()=>project.files.find(f=>f.name===project.stage.model))
const backgrounds=[['mist','青雾','#b2d2cf'],['sand','暖杏','#f3caa2'],['night','夜蓝','#374568'],['clear','透明','transparent']]
function importFiles(files){
  hover.value=false
  if(!state.busy&&!props.disabled)props.studio.add(files)
}
</script>
<template>
  <section class="asset-desk" aria-label="素材管理" @dragover.prevent="hover=true" @dragleave.self="hover=false" @drop.prevent="importFiles($event.dataTransfer.files)">
    <input hidden ref="picking" type="file" multiple accept=".glb,.png,.jpg,.jpeg,.webp,.mp3,.wav,.ogg" @change="importFiles($event.target.files);$event.target.value=''">
    <button class="drop" :class="{hover}" :disabled="state.busy||disabled" @click="picking.click()">
      <CloudUploadOutline class="asset-icon"/><span>{{state.busy||disabled?'正在读取…':'导入素材或拖到这里'}}</span>
      <small>GLB 模型 · PNG / JPG / WebP · MP3 / WAV / OGG</small>
    </button>
    <p v-if="state.error" role="alert">{{state.error}}</p>
    <div class="line meta"><strong>作品素材 · {{project.files.length}}</strong><small>{{total?sizeText(total):'0 KB'}} / 24 MB</small></div>
    <div class="asset-items">
      <div v-for="f in project.files" :key="f.name" class="item" :class="{active:f.name===project.stage.model}">
        <img v-if="f.kind==='image'" :src="'data:'+f.mime+';base64,'+f.b64" alt="">
        <component v-else :is="f.kind==='glb'?CubeOutline:MusicalNotesOutline" class="asset-icon"/>
        <div class="name"><b :title="f.name">{{f.name}}</b><small>{{sizeText(f.size)}}{{f.info?' · '+f.info.clips.length+' 个动作':''}}</small></div>
        <button v-if="f.kind==='glb'" class="tiny" :disabled="state.busy" @click="studio.show(f.name===project.stage.model?'':f.name)">{{f.name===project.stage.model?'停用':'展示'}}</button>
        <button v-else class="tiny" :disabled="state.busy" @click="studio.insert(f)">插入</button>
        <button class="erase" :aria-label="'移除 '+f.name" :disabled="state.busy" @click="studio.remove(f)"><CloseOutline/></button>
      </div>
    </div>
    <template v-if="model">
      <div class="line meta"><strong>模型视图</strong><button class="tiny" @click="command('home')"><RefreshOutline/> 复位视角</button></div>
      <div class="line details"><span>{{model.info.triangles.toLocaleString()}} 三角面</span><span>{{playback.bones}} 根骨骼</span><button class="tiny" :disabled="!playback.bones" :aria-pressed="playback.overlay" @click="command('bones',!playback.overlay)">显示骨骼</button></div>
      <div class="line swatches"><button v-for="[key,title,fill] in backgrounds" :key="key" :aria-pressed="project.stage.background===key" @click="command('background',key)"><i :style="{backgroundColor:fill}"/>{{title}}</button></div>
      <small>拖动旋转，滚轮缩放。保存时保留背景、动作、速度和循环设置，视角和骨骼辅助线仅供预览。</small>
    </template>
    <small v-else>选择自带贴图的 GLB 2.0，可直接预览模型和内置动作。图片和声音可插入 index.html，也可用 ccAssets.url 读取。</small>
    <small class="foot">单个素材上限 16 MB，每个作品最多 32 个。保存后素材随作品一起打包。</small>
  </section>
</template>
<style scoped>
.asset-desk{min-height:220px;flex:1;overflow:auto;display:flex;flex-direction:column;gap:10px;scrollbar-width:thin;color:var(--text);font-size:13px;padding:1px 4px 4px 1px}
.asset-desk>*{flex-shrink:0}
.asset-desk button{font:inherit;cursor:pointer;color:inherit;border:1px solid var(--line);background:transparent;border-radius:10px;display:inline-flex;align-items:center;justify-content:center;gap:5px;padding:5px 8px;transition:background .16s}
.asset-desk button:disabled{opacity:.5;cursor:default}
.asset-desk button:hover:not(:disabled),.asset-desk .hover,.asset-desk button[aria-pressed=true]{color:var(--accent);background:color-mix(in srgb,var(--accent) 10%,transparent);border-color:color-mix(in srgb,var(--accent) 45%,transparent)}
.asset-desk .drop{width:100%;border:1px dashed color-mix(in srgb,var(--accent) 54%,transparent);border-radius:14px;background:color-mix(in srgb,var(--accent) 4%,transparent);padding:14px 6px;flex-wrap:wrap;color:var(--accent);font-weight:600}
.drop small{width:100%;font-size:11px}
.asset-desk small{display:block;color:var(--muted);font-size:12px;line-height:1.65;font-weight:400}
.asset-desk .foot{border-top:1px solid var(--line);padding-top:10px;margin-top:auto}
.asset-icon{width:22px;height:22px;flex:none;color:var(--accent)}
.line,.item{display:flex;align-items:center;gap:6px;justify-content:space-between;flex-wrap:wrap}
.meta{margin-top:6px}
.item{padding:9px;border-radius:12px;border:1px solid var(--line);flex-wrap:nowrap;gap:9px}
.item+.item{margin-top:6px}
.item.active{background:color-mix(in srgb,var(--accent) 5%,transparent)}
.item img{width:30px;height:30px;object-fit:cover;border-radius:6px}
.item .name{min-width:0;flex:1}
.item b{display:block;font-weight:600;overflow:hidden;white-space:nowrap;text-overflow:ellipsis}
.asset-desk .tiny,.asset-desk .swatches button{font-size:12px}
.asset-desk .erase{padding:4px;border:none;color:var(--muted)}
.erase svg,.tiny svg{width:15px;height:15px}
.swatches button{flex:1;white-space:nowrap;min-width:56px;padding-inline:4px}
.swatches i{width:12px;height:12px;border-radius:50%;border:1px solid #899ba774}
.details{font-size:12px;color:var(--muted)}
.asset-desk p{color:#c35942;overflow-wrap:anywhere;margin:0}
</style>
