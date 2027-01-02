<script setup>
import { computed, ref, watch } from 'vue'
import { PlayOutline, PauseOutline, PlaySkipBackOutline, PlaySkipForwardOutline, RepeatOutline } from '@vicons/ionicons5'
const props=defineProps({studio:{type:Object,required:true},fps:{type:Number,default:30}})
const {project,playback:p,state,command}=props.studio
const tools=ref(false), mark=ref(0)
const sounds=computed(()=>project.files.filter(f=>f.kind==='audio'))
const cue=computed(()=>project.stage.cues[p.index])
watch(()=>[p.index,p.ready],()=>{mark.value=0})
function setSound(name){
  command('cue',name?{name,time:p.time}:null)
}
function step(dir){
  const rate=props.fps===60?60:30
  const frame=p.time*rate
  command('seek',(dir<0?Math.ceil(frame-1e-6)-1:Math.floor(frame+1e-6)+1)/rate)
}
</script>
<template>
  <section v-if="project.stage.model" class="model-time" aria-label="动作时间轴">
    <span v-if="state.error&&!p.ready" role="alert">{{state.error}}</span>
    <span v-else-if="!p.ready">正在加载模型和动作…</span>
    <span v-else-if="!p.clips.length">静态模型 · 可旋转查看，文件内没有动作</span>
    <template v-else>
      <div class="transport">
        <select aria-label="选择动作" :value="p.index" @change="command('select',+$event.target.value)">
          <option v-for="(name,i) in p.clips" :key="i" :value="i">{{name}}</option>
        </select>
        <div class="keys">
          <button aria-label="上一帧" title="上一帧" @click="step(-1)"><PlaySkipBackOutline/></button>
          <button class="play" :aria-label="p.playing?'暂停动作':'播放动作'" @click="command('play',!p.playing)"><PauseOutline v-if="p.playing"/><PlayOutline v-else/></button>
          <button aria-label="下一帧" title="下一帧" @click="step(1)"><PlaySkipForwardOutline/></button>
        </div>
        <output>{{p.time.toFixed(2)}} <span>/ {{p.duration.toFixed(2)}} s</span></output>
        <select aria-label="播放速度" :value="project.stage.speed" @change="command('speed',+$event.target.value)">
          <option v-for="v in [.25,.5,1,1.5,2]" :key="v" :value="v">{{v}}×</option>
        </select>
        <button class="inspect" :aria-expanded="tools" :aria-pressed="tools" @click="tools=!tools">精调</button>
        <button title="循环播放" :disabled="!!p.to"  aria-label="循环播放" :aria-pressed="project.stage.repeat" @click="command('repeat',!project.stage.repeat)"><RepeatOutline/></button>
      </div>
      <div v-if="tools" class="precision">
        <button class="inspect" title="在当前帧设定起点" @click="mark=p.time;command('range',[0,0])">起点 {{mark.toFixed(2)}}</button>
        <button v-if="!p.to" class="inspect" title="移动到终点，点击即可循环这段动作" :disabled="p.time-mark<.05" @click="command('range',[mark,p.time])">循环到此</button>
        <button v-else class="inspect" aria-pressed="true" @click="command('range',[0,0]);mark=0">取消片段 · {{p.to.toFixed(2)}}</button>
        <button class="inspect" :aria-pressed="p.ghost" title="暂停后用青色和橙色叠看前后帧" @click="command('play',false);command('ghost',!p.ghost)">前后帧叠看</button>
        <template v-if="sounds.length">
          <select aria-label="当前帧配音" :value="cue?.name||''" @change="setSound($event.target.value)">
            <option value="">{{cue?'移除配音':'当前帧配音'}}</option>
            <option v-for="f in sounds" :key="f.name" :value="f.name">{{f.name}}</option>
          </select>
          <button v-if="cue" class="inspect" title="将声音移动到当前帧" @click="setSound(cue.name)">对齐 · {{cue.time.toFixed(2)}} s</button>
        </template>
        <span v-else>导入音频后可给当前帧配音</span>
      </div>
      <div v-if="tools && (cue || p.to)" class="markers" aria-hidden="true">
        <i v-if="p.to" :style="{left:100*p.from/p.duration+'%',width:100*(p.to-p.from)/p.duration+'%'}"></i>
        <b v-if="cue" :style="{left:100*cue.time/p.duration+'%'}"></b>
      </div>
      <input aria-label="动作进度"   type="range" min="0" :max="p.duration" step="any" :value="p.time" @input="command('seek',+$event.target.value)" />
    </template>
  </section>
</template>
<style scoped>
.model-time{flex:none;display:flex;flex-direction:column;gap:7px;background:var(--panel);border:1px solid var(--line);border-radius:16px;padding:11px 15px 9px;font-size:13px;color:var(--text)}
.transport,.keys{display:flex;align-items:center;gap:8px;flex-wrap:wrap}
.keys{gap:4px}
.model-time button,.model-time select{height:31px;padding:4px 8px;cursor:pointer;background:var(--panel);color:var(--text);border-radius:9px;border:1px solid var(--line);font:inherit}
.model-time option{background:var(--bg);color:var(--text)}
.model-time select:first-child{max-width:35%;min-width:96px;text-overflow:ellipsis}
.model-time button{width:32px;display:grid;place-items:center;padding:0;border-radius:50%;border-color:transparent}
.model-time button:hover,.model-time button[aria-pressed=true]{background:color-mix(in srgb,var(--accent) 12%,transparent);color:var(--accent)}
.model-time button.play{background:var(--accent);color:white}
.model-time svg{width:16px;height:16px}
.model-time output{font:12px ui-monospace,Consolas,monospace;margin-right:auto}
.model-time output span{color:var(--muted)}
.model-time input{width:100%;box-sizing:border-box;cursor:ew-resize;margin:0;height:20px;accent-color:var(--accent);background:repeating-linear-gradient(90deg,var(--line) 0 1px,transparent 1px 2%) left bottom/100% 4px no-repeat}
.precision{display:flex;gap:6px;align-items:center;flex-wrap:wrap;font-size:12px}
.precision select{max-width:170px}
.precision span{color:var(--muted)}
.model-time button.inspect{border-radius:9px;border:1px solid var(--line);width:auto;padding:0 9px;font-size:12px}
.model-time button:disabled{opacity:.5;cursor:default}
.markers{position:relative;margin:1px 8px -8px;height:4px}
.markers i,.markers b{position:absolute;background:var(--accent);height:4px;border-radius:2px;opacity:.6}
.markers b{background:#d48340;width:7px;height:7px;transform:translate(-50%,-1px) rotate(45deg);opacity:1}
</style>
