<script setup>
import {ref,watch} from 'vue'
const props=defineProps({pages:Array})
const emit=defineEmits(['edit'])
const tab=ref(0)
const drafts=ref({})
function slide(item,value,commit=false) {
  if (commit) delete drafts.value[item.id]
  else drafts.value[item.id]=value
  edit(item,value,commit)
}
function selectTab(i,e) {
  tab.value=i
  const scroll=e.currentTarget.closest('.cs-wb-props')
  if(scroll) scroll.scrollTop=0
}
watch(()=>props.pages.length,()=>{tab.value=0})
function edit(item,value,commit=true){
  emit('edit',{type:'control',id:item.id,value,commit})
}
</script>

<template>
  <div class="native-editor">
    <nav v-if="pages.length>1">
      <button v-for="(page,i) in pages" :key="i" :aria-pressed="i===tab" @click="selectTab(i,$event)">{{ page.title }}</button>
    </nav>
    <section :key="tab">
      <slot v-if="tab===0"/>
      <div v-for="(row,n) in pages[tab]?.rows" :key="n" class="setting" :class="{stack:row.items.length>2}">
        <span v-if="row.label">{{ row.label }}</span>
        <div class="inputs">
          <template v-for="item in row.items" :key="item.id">
            <button v-if="item.type==='button'" :disabled="item.disabled" :aria-pressed="item.active"
              :aria-label="item.swatch||item.label" :class="{dot:item.swatch}" :style="item.swatch?{backgroundColor:item.swatch}:{}"
              @click="edit(item)">{{ item.swatch?'':item.label }}</button>
            <select v-else-if="item.type==='select'" :aria-label="row.label" :disabled="item.disabled" :value="item.value" @change="edit(item,$event.target.value)">
              <option v-for="o in item.options" :key="o[0]" :value="o[0]">{{ o[1] }}</option>
            </select>
            <template v-else-if="item.type==='range'">
              <input type="range" :aria-label="row.label" :disabled="item.disabled" :min="item.min" :max="item.max" :step="item.step||1"
                :value="drafts[item.id]??item.value" @input="slide(item,$event.target.value)" @change="slide(item,$event.target.value,true)">
              <output>{{ drafts[item.id]??item.value }}{{item.unit}}</output>
            </template>
            <input v-else-if="item.type==='color'" type="color" :aria-label="row.label+'自选颜色'" :disabled="item.disabled"
              :value="item.value" @change="edit(item,$event.target.value)">
          </template>
        </div>
      </div>
    </section>
  </div>
</template>

<style scoped>
.native-editor{font-size:13px;color:var(--text);min-width:0;flex:none}
nav,.inputs,.setting{display:flex;align-items:center;gap:6px}
nav{position:sticky;top:0;z-index:2;padding:3px;border:1px solid var(--line);border-radius:14px;margin-bottom:6px;background:var(--panel)}
.setting{padding:9px 0;justify-content:space-between;gap:10px;flex-wrap:wrap;border-bottom:1px solid var(--line)}
.setting:last-child{border:0}
.setting>span{font-weight:550;overflow-wrap:anywhere}
.stack>span{width:100%}
.setting:not(.stack)>.inputs{min-width:0}
.setting:not(.stack) select{min-width:0}
.setting.stack>.inputs{flex-basis:100%}
.inputs{flex:1;flex-wrap:wrap;justify-content:flex-end;min-width:min(150px,100%)}
button,select{border:1px solid var(--line);background:var(--panel);font:inherit;color:inherit;padding:6px 9px;min-height:31px;border-radius:10px;cursor:pointer;overflow-wrap:anywhere;max-width:100%}
nav button,.stack button:not(.dot){flex:1 0 auto;border-color:transparent;background:transparent}
.stack button:not(.dot){border-color:var(--line);padding:5px 8px}
button[aria-pressed=true]:not(.dot),button:hover:not(:disabled,.dot){background:color-mix(in srgb,var(--accent,#3688d4) 15%,var(--panel));border-color:var(--accent,#3688d4);font-weight:600}
button:disabled,select:disabled{opacity:.45;cursor:default}
select{flex:1;color-scheme:inherit}
option{background:var(--bg);color:var(--text)}
input[type=range]{flex:1;min-width:65px;width:70px;accent-color:var(--accent,#3688d4)}
output{font-variant-numeric:tabular-nums;min-width:38px;text-align:right}
.dot,input[type=color]{width:26px;height:26px;min-height:0;padding:0;cursor:pointer;border:1px solid var(--line);border-radius:50%}
.dot[aria-pressed=true]{outline:2px solid var(--accent,#3688d4);outline-offset:2px}
input[type=color]{border-radius:7px;width:38px;margin-left:auto}
</style>
