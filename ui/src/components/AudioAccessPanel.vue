<script setup>
import { computed } from 'vue'
const p=defineProps({access:{type:Object,required:true},desktop:Boolean,compact:Boolean})
const a=computed(()=>p.access)
const hasPreview=computed(()=>a.value.preview?.granted||a.value.preview?.status==='pending')
const labels={pending:'等待授权',starting:'正在启动',active:'采样中',paused:'已暂停',revoked:'关闭',unavailable:'不可用'}
const status=r=>r?.status==='active'&&!r.spectrum?'等待频谱':labels[r?.status]||'关闭'
const value=n=>typeof n==='number'&&Number.isFinite(n)?Math.round(n*100)+'%':'—'
const graph=r=>r?.spectrum?.bins?Array.from({length:32},(_,i)=>Math.max(...r.spectrum.bins.slice(i*4,i*4+4))):[]
const bandNames=[['low','低频'],['mid','中频'],['high','高频'],['rms','响应强度']]
</script>
<template>
  <details class="audio-panel" :class="{'audio-compact':compact}" :open="a.previewDeclared&&!compact" data-testid="audio-panel">
    <summary class="audio-head">
      <span class="audio-mark"><svg viewBox="0 0 24 24" aria-hidden="true"><path d="M2 12h2m2-5v10m4-14v18m4-15v12m4-9v6m2-3h2"/></svg></span>
      <span class="audio-heading"><strong>音频律动</strong><small>独立权限 · 本机播放频谱</small></span>
      <span class="chip" :class="{live:a.preview?.status==='active'}">{{ a.previewDeclared?status(a.preview):'未声明' }}</span>
    </summary>
    <div class="audio-body">
      <p class="note">{{ a.previewNotice }}</p>
      <template v-if="a.previewDeclared">
        <div class="section"><b>试玩 / 代码预览</b><span>{{ hasPreview?'本次会话':'默认关闭' }}</span></div>
        <div v-if="!hasPreview" class="actions">
          <button type="button" class="btn sm primary" data-testid="audio-preview-grant" :disabled="!a.previewReady" @click="a.grantPreview($event)">允许本次频谱</button>
          <button type="button" class="btn sm ghost" data-testid="audio-preview-deny" @click="a.denyPreview($event)">拒绝</button>
        </div>
        <div v-else class="actions"><button type="button" class="btn sm" data-testid="audio-preview-revoke" @click="a.userRevokePreview($event)">撤回频谱授权</button><span class="chip" :class="{live:a.preview?.status==='active'}">{{ status(a.preview) }}</span></div>
        <div v-if="a.preview?.reason" class="reason" role="status">{{ a.preview.reason }}</div>
        <div class="meter" data-testid="audio-meter">
          <svg viewBox="0 0 160 38" preserveAspectRatio="none" aria-hidden="true">
            <path d="M0 8H160M0 20H160M0 32H160" class="gridline"/><path d="M0 36H160" class="baseline"/>
            <g v-if="a.preview?.spectrum" data-testid="audio-bars"><rect v-for="(v,i) in graph(a.preview)" :key="i" :x="i*5+.7" :y="36-v*32" width="3.6" :height="v*32" rx="0.9" :opacity="0.58+i*.012"/></g>
          </svg>
          <div class="axes"><span>低频</span><span>128 个频段</span><span>高频</span></div>
        </div>
        <div class="bands" data-testid="audio-bands">
          <div v-for="[key,label] in bandNames" :key="key"><span>{{label}}</span><b>{{value(a.preview?.spectrum?.[key])}}</b></div>
        </div>
        <p class="note tiny">0% 表示当前频段无声或很弱；— 表示无授权或暂不可用。撤回即清空；采集失效需手动重新授权。</p>
      </template>
      <template v-if="desktop">
        <div class="line"></div><div class="section"><b>桌面独立授权</b><span>{{ a.desktopScope }}</span></div>
        <p class="note">{{ !a.desktopDeclared?'作品未声明 audioSpectrum，不读取频谱。':!a.desktopCanGrant?'先在所选真实屏幕应用同一作品，再明确授权。':'仅选定屏幕的当前作品，不自动扩展新插入屏幕；与硬件、试玩、作品发声无关。' }}</p>
        <div v-if="a.desktopDeclared" class="actions">
          <button type="button" class="btn sm primary" data-testid="audio-desktop-grant" :disabled="!a.desktopCanGrant||!!a.desktopPending" @click="a.grantDesktop($event)">允许所选桌面</button>
          <button v-if="a.desktopCanRevoke" type="button" class="btn sm" data-testid="audio-desktop-revoke" :disabled="!!a.desktopPending" @click="a.revokeDesktop($event)">撤回所选</button>
          <button v-else type="button" class="btn sm ghost" data-testid="audio-desktop-deny" @click="a.denyDesktop($event)">拒绝</button>
        </div>
        <div v-if="a.desktopPending||a.desktopReason" class="reason" role="status">{{ a.desktopPending?'等待本机确认…':a.desktopReason }}</div>
        <div v-for="row in a.desktopRows" :key="row.device" class="screen"><div class="section"><b>屏幕 {{row.monitor+1}}{{row.primary?' · 主屏':''}}</b><span class="chip" :class="{live:row.status==='active'}">{{row.applied?status(row):'未应用'}}</span></div>
          <div v-if="row.granted" class="bands"><div v-for="[key,label] in bandNames" :key="key"><span>{{label}}</span><b>{{value(row.spectrum?.[key])}}</b></div></div>
          <small v-if="row.reason" class="note">{{ row.reason }}</small>
        </div>
      </template>
      <p v-else-if="a.previewDeclared" class="note">桌面使用前，先保存并应用作品，再到试玩工坊单独授权。</p>
      <div v-if="a.globalCount" class="global"><small>本次会话有 {{a.globalCount}} 个桌面频谱授权</small><button type="button" class="btn sm ghost" data-testid="audio-revoke-all-panel" @click="a.revokeAll($event)">撤回全部</button></div>
    </div>
  </details>
</template>
<style scoped>
.audio-panel{min-width:0;flex:none;border:1px solid var(--line-2);border-radius:12px;background:var(--panel-2);color:var(--text);overflow:hidden;margin:0 0 7px}.audio-compact{max-height:min(320px,42vh);overflow-y:auto}
.audio-head{list-style:none;cursor:pointer;padding:9px 11px;display:flex;align-items:center;gap:8px;justify-content:space-between}.audio-head::-webkit-details-marker{display:none}.audio-head:after{content:'⌄';color:var(--dim);font-size:14px}.audio-panel[open]>.audio-head:after{transform:rotate(180deg)}
.audio-mark{flex:none;width:30px;height:30px;border-radius:8px;display:grid;place-items:center;background:var(--accent-soft);color:var(--accent)}.audio-mark svg{width:20px;height:20px;fill:none;stroke:currentColor;stroke-width:1.8;stroke-linecap:round}.audio-heading{min-width:0;flex:1}.audio-heading strong{display:block;font-size:12.8px;line-height:1.25}.audio-heading small{display:block;color:var(--sub);font-size:10.4px;margin-top:2px}
.audio-body{display:grid;gap:8px;padding:0 11px 11px}.chip{white-space:nowrap;padding:2px 7px;border:1px solid var(--line-2);background:var(--panel);color:var(--sub);border-radius:999px;font-size:10.4px;font-weight:600}.live{color:var(--ok);border-color:color-mix(in srgb,var(--ok) 38%,transparent)}
.note{margin:0;color:var(--sub);font-size:11px;line-height:1.55;overflow-wrap:anywhere}.tiny{color:var(--dim);font-size:10.5px}.section,.global{display:flex;justify-content:space-between;align-items:center;flex-wrap:wrap;gap:5px}.section b{font-size:11.8px}.section span,.global small{font-size:10.5px;color:var(--sub)}
.actions{display:flex;align-items:center;gap:6px;flex-wrap:wrap}.actions .btn,.global .btn{padding:3px 8px;font-size:11px;min-height:26px}.reason{border-radius:7px;background:var(--panel);color:var(--sub);font-size:10.8px;padding:6px 8px;overflow-wrap:anywhere}
.meter{border:1px solid var(--line);border-radius:8px;background:var(--panel);padding:5px 7px 3px;min-width:0}.meter svg{width:100%;height:53px;display:block;fill:var(--accent)}.gridline{stroke:var(--line-2);stroke-width:.5;fill:none}.baseline{stroke:var(--line-2);stroke-width:.8;fill:none}.axes{display:flex;justify-content:space-between;gap:4px;font-size:9.5px;color:var(--dim)}
.bands{display:grid;grid-template-columns:repeat(4,minmax(0,1fr));gap:4px}.bands div{min-width:0;border:1px solid var(--line);border-radius:6px;background:var(--panel);padding:5px 4px}.bands span{font-size:10px;display:block;color:var(--sub);white-space:nowrap}.bands b{display:block;font-size:12px;font-variant-numeric:tabular-nums;overflow-wrap:anywhere}
.line{height:1px;background:var(--line-2);margin:3px 0}.screen{display:grid;gap:5px;border:1px solid var(--line);border-radius:8px;padding:6px}.global{padding-top:6px;border-top:1px solid var(--line)}
</style>
