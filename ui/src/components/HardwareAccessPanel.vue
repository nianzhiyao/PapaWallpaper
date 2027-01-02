<script setup>
import { computed } from 'vue'
const p=defineProps({
  preview:Object,declared:Boolean,ready:Boolean,notice:String,compact:Boolean,
  desktop:Boolean,desktopDeclared:Boolean,desktopRows:{type:Array,default:()=>[]},desktopScope:String,
  desktopCanGrant:Boolean,desktopCanRevoke:Boolean,desktopPending:Object,desktopReason:String,globalCount:Number
})
const emit=defineEmits(['grant','deny','revoke','desktop-grant','desktop-deny','desktop-revoke','revoke-all'])
const present=v=>typeof v==='number'&&Number.isFinite(v)
const value=(v,suffix='',digits=0)=>present(v)?v.toFixed(digits)+suffix:'—'
const statusLabel=r=>r?.status==='pending'?'等待授权':r?.status==='active'?(r.metrics?.available===false?'采集不可用':r.metrics?'采样中':'等待采样'):r?.status==='paused'?'已暂停':r?.status==='unavailable'?'不可用':'关闭'
const memory=m=>present(m?.memoryUsedMiB)&&present(m?.memoryTotalMiB)?`${m.memoryUsedMiB.toFixed(0)} / ${m.memoryTotalMiB.toFixed(0)} MiB`:'—'
const temperature=(r,k)=>r?.status==='active'&&r?.metrics&&!present(r.metrics[k])?'不可用':value(r?.metrics?.[k],'°C',1)
const items=r=>[
 ['CPU 占用',value(r?.metrics?.cpuPercent,'%',1)],
 ['GPU 占用',value(r?.metrics?.gpuPercent,'%',1)+(r?.metrics?.gpuPartial===true?' · 部分可读':'')],
 ['CPU / GPU 温度',temperature(r,'cpuTemperatureC')+' / '+temperature(r,'gpuTemperatureC')],
 ['热区温度',temperature(r,'thermalZoneC')],
 ['系统内存',memory(r?.metrics)],
 ['进程树专用',value(r?.metrics?.processTreePrivateMiB,' MiB')],
 ['进程树工作集',value(r?.metrics?.processTreeWorkingSetMiB,' MiB')+(r?.metrics?.processTreePartial===true?' · 部分统计':'')],
]
const hasPreview=computed(()=>p.preview?.granted||p.preview?.status==='pending')
const canDesktop=computed(()=>p.desktopCanGrant&&!p.desktopPending)
</script>
<template>
  <details class="hw-panel" :class="{ 'hw-panel-compact': compact }" :open="declared && !compact" data-testid="hardware-panel">
    <summary class="hw-head">
      <div class="hw-heading"><span class="hw-mark"><svg viewBox="0 0 24 24" aria-hidden="true"><rect x="5" y="5" width="14" height="14" rx="3"/><path d="M9 1v4m6-4v4M9 19v4m6-4v4M1 9h4m-4 6h4m14-6h4m-4 6h4m-14 0v-6h6v6z"/></svg></span><span><strong>硬件监控</strong><small>独立权限 · 仅本机只读</small></span></div>
      <span class="hw-chip" :class="{ 'hw-live': preview?.status==='active' }">{{ declared ? statusLabel(preview) : '未声明' }}</span>
    </summary>
    <div class="hw-body">
      <p class="hw-note">{{ notice }}</p>
      <template v-if="declared">
        <div class="hw-section-title"><b>试玩 / 代码预览</b><span>{{ hasPreview?'本次会话':'默认关闭' }}</span></div>
        <div v-if="!hasPreview" class="hw-actions">
          <button type="button" class="btn sm primary" data-testid="preview-grant" :disabled="!ready" @click="emit('grant',$event)">允许本次预览</button>
          <button type="button" class="btn sm ghost" data-testid="preview-deny" @click="emit('deny',$event)">拒绝</button>
        </div>
        <div v-else class="hw-actions">
          <button type="button" class="btn sm" data-testid="preview-revoke" @click="emit('revoke',$event)">撤回预览授权</button>
          <span class="hw-chip" :class="{ 'hw-live': preview?.status==='active' }">{{ statusLabel(preview) }}</span>
        </div>
        <div v-if="preview?.reason" class="hw-reason" role="status">{{ preview.reason }}</div>
        <div class="hw-fps">
          <div><span>目标 / 上限</span><strong data-testid="preview-target">{{ value(preview?.targetFps, ' FPS') }}</strong></div>
          <div><span>实际绘制 FPS</span><strong data-testid="preview-draw">{{ value(preview?.drawFps,'',1) }}</strong></div>
        </div>
        <dl class="hw-metrics" data-testid="preview-metrics">
          <div v-for="row in items(preview)" :key="row[0]"><dt>{{ row[0] }}</dt><dd>{{ row[1] }}</dd></div>
        </dl>
        <p class="hw-note hw-tiny">实际绘制依赖作品主动报帧；未报告或传感器不可用时显示 —。<span v-if="present(preview?.metrics?.sampleAgeMs)">采样距今 {{ (preview.metrics.sampleAgeMs/1000).toFixed(1) }} 秒。</span></p>
      </template>
      <template v-if="desktop">
        <div class="hw-line"></div>
        <div class="hw-section-title"><b>桌面独立授权</b><span>{{ desktopScope }}</span></div>
        <p class="hw-note">{{ !desktopDeclared ? '作品未声明 hardware，桌面不允许访问。' : !desktopCanGrant ? '先在所选真实屏幕应用同一作品，再明确授权。' : '仅所选屏幕、当前作品；不自动扩展到新插入屏幕。与试玩授权无关。' }}</p>
        <div v-if="desktopDeclared" class="hw-actions">
          <button type="button" class="btn sm primary" data-testid="desktop-grant" :disabled="!canDesktop" @click="emit('desktop-grant',$event)">允许所选桌面</button>
          <button v-if="desktopCanRevoke" type="button" class="btn sm" :disabled="!!desktopPending" data-testid="desktop-revoke" @click="emit('desktop-revoke',$event)">撤回所选</button>
          <button v-else type="button" class="btn sm ghost" data-testid="desktop-deny" @click="emit('desktop-deny',$event)">拒绝</button>
        </div>
        <p v-if="desktopPending" class="hw-reason">等待本机确认…</p><p v-if="desktopReason" class="hw-reason" role="status">{{ desktopReason }}</p>
        <div v-for="row in desktopRows" :key="row.device" class="hw-screen">
          <div class="hw-screen-head"><b>屏幕 {{ row.monitor+1 }}<span v-if="row.primary"> · 主屏</span></b><span class="hw-chip" :class="{'hw-live':row.status==='active'}">{{ row.applied?statusLabel(row):'未应用' }}</span></div>
          <div v-if="row.granted" class="hw-fps"><div><span>目标 / 上限</span><strong>{{ value(row.targetFps,' FPS') }}</strong></div><div><span>桌面实际绘制</span><strong>{{ value(row.drawFps,' FPS',1) }}</strong></div></div>
          <dl v-if="row.granted" class="hw-metrics"><div v-for="item in items(row)" :key="item[0]"><dt>{{ item[0] }}</dt><dd>{{ item[1] }}</dd></div></dl>
          <small v-if="row.reason" class="hw-note">{{ row.reason }}</small>
        </div>
      </template>
      <template v-else-if="declared"><p class="hw-note">如需桌面读取，请先保存并应用作品，再到试玩工坊单独授权。</p></template>
      <div v-if="globalCount" class="hw-global"><span>本次会话有 {{ globalCount }} 个桌面授权（含其他作品）</span><button type="button" class="btn sm ghost" data-testid="revoke-all-panel" @click="emit('revoke-all',$event)">撤回全部</button></div>
    </div>
  </details>
</template>
<style scoped>
.hw-panel{flex:none;min-width:0;border:1px solid var(--line-2);border-radius:12px;background:var(--panel-2);color:var(--text);overflow:hidden;margin:0 0 7px}
.hw-panel-compact{max-height: min(320px, 42vh);overflow-y:auto;}
.hw-head{display:flex;align-items:center;justify-content:space-between;gap:8px;cursor:pointer;padding:9px 11px;list-style:none}
.hw-head::-webkit-details-marker{display:none}.hw-head::after{content:'⌄';color:var(--dim);font-size:14px}.hw-panel[open]>.hw-head::after{transform:rotate(180deg)}
.hw-heading{display:flex;align-items:center;gap:8px;flex:1;min-width:0}.hw-heading strong{display:block;font-size:12.8px;line-height:1.25}.hw-heading small{display:block;color:var(--sub);font-size:10.4px;margin-top:2px}
.hw-mark{width:30px;height:30px;border-radius:8px;display:grid;place-items:center;background:var(--accent-soft);color:var(--accent);flex:none}.hw-mark svg{width:19px;height:19px;stroke:currentColor;fill:none;stroke-width:1.7;stroke-linejoin:round;stroke-linecap:round}
.hw-chip{white-space:nowrap;padding:2px 7px;border:1px solid var(--line-2);background:var(--panel);color:var(--sub);border-radius:999px;font-size:10.4px;font-weight:600}.hw-live{color:var(--ok);border-color:color-mix(in srgb,var(--ok) 38%,transparent)}
.hw-body{padding:0 11px 11px;display:grid;gap:8px}.hw-note{font-size:11px;color:var(--sub);line-height:1.55;margin:0;overflow-wrap:anywhere}.hw-tiny{font-size:10.5px;color:var(--dim)}.hw-section-title{display:flex;gap:4px;justify-content:space-between;align-items:center;flex-wrap:wrap}.hw-section-title b{font-size:11.8px}.hw-section-title span{font-size:10.5px;color:var(--sub)}
.hw-actions{display:flex;align-items:center;flex-wrap:wrap;gap:6px}.hw-actions .btn,.hw-global .btn{font-size:11px;min-height:26px;padding:3px 8px}.hw-actions .btn:disabled{opacity:.45;pointer-events:none}
.hw-reason{margin:0;padding:6px 8px;border-radius:7px;background:var(--panel);font-size:10.8px;color:var(--sub);overflow-wrap:anywhere}
.hw-fps{display:grid;grid-template-columns:1fr 1fr;gap:6px}.hw-fps div{background:var(--panel);border:1px solid var(--line);border-radius:8px;padding:6px 8px;min-width:0}.hw-fps span{display:block;font-size:10.4px;color:var(--dim)}.hw-fps strong{display:block;font-size:16px;font-weight:630;font-variant-numeric:tabular-nums;overflow-wrap:anywhere}
.hw-metrics{margin:0;display:grid;gap:0}.hw-metrics>div{display:flex;align-items:flex-start;justify-content:space-between;gap:8px;padding:4px 0;border-bottom:1px solid var(--line)}.hw-metrics dt{font-size:10.8px;color:var(--sub);white-space:nowrap}.hw-metrics dd{font-size:11px;font-variant-numeric:tabular-nums;text-align:right;overflow-wrap:anywhere;margin:0}
.hw-line{height:1px;background:var(--line-2);margin:3px 0}.hw-screen{border:1px solid var(--line);border-radius:8px;padding:6px;display:grid;gap:5px}.hw-screen-head,.hw-global{display:flex;align-items:center;justify-content:space-between;gap:6px;flex-wrap:wrap}.hw-screen-head b{font-size:11px}.hw-screen-head b span,.hw-global span{color:var(--sub);font-size:10.5px;font-weight:400}.hw-global{padding-top:6px;border-top:1px solid var(--line)}
</style>
