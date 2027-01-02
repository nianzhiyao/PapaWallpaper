<script setup>
import { computed, onMounted, ref } from 'vue'
import { RefreshOutline, CopyOutline, ChevronForwardOutline, SyncOutline, ChevronDownOutline, BookOutline, HardwareChipOutline } from '@vicons/ionicons5'
import OfficialPortal from './OfficialPortal.vue'
import UsageChoice from './UsageChoice.vue'

const props = defineProps({
  appName: String, icon: String, official: Boolean, store: Boolean, version: String, build: Object,
  origin: String, channel: String, auto: Boolean, usage: Boolean, update: Object, portal: Object
})
const emit = defineEmits(['open','refresh','check','notes','copy','auto','usage'])
const here = ref()
const online = computed(() => props.official && !!props.channel)
const busy = computed(() => props.update.checking || props.update.downloading || props.portal.syncing)
onMounted(() => {
  const pane = here.value.closest('.set-pane')
  if (pane) pane.scrollTop = 0
  if (online.value && props.auto) emit('refresh', false)
})
</script>

<template>
  <div class="papa-about" ref="here">
    <section class="identity">
      <div class="title">
        <h2>{{ appName }}</h2>
        <button class="version" @click="emit('copy')" aria-label="复制版本信息" title="复制版本信息">v{{ version }} <CopyOutline/></button>
      </div>
      <div class="edition">{{ store ? 'PapaWallpaper  ·  Microsoft Store' : official ? (channel === 'dev' ? 'PapaWallpaper  ·  内测版' : channel === 'beta' ? 'PapaWallpaper  ·  公测版' : 'PapaWallpaper  ·  正式版') : '社区构建 · 非官方' }}</div>
      <div class="actions">
        <button v-if="online" class="check" :disabled="busy" @click="emit('check')"><RefreshOutline/>{{ store ? '前往微软商店检查更新' : update.checking ? '检查中…' : '立即检查更新' }}</button>
        <button v-if="build.notes.length" class="log" @click="emit('notes')">本版更新日志<ChevronForwardOutline/></button>
        <button v-if="!official" class="log" @click="emit('open','https://bz.yuwenjian.cc/')">原项目官网 ↗</button>
      </div>
    </section>
    <OfficialPortal v-if="online" :data="portal.data" :sync="portal" :origin="origin" :busy="busy"
      @refresh="emit('refresh', true)" @open="emit('open',$event)" />
    <section class="preferences" v-if="online">
      <div class="update-row">
        <SyncOutline/>
        <div>
          <b>{{ store ? '自动同步公告' : '自动检查更新' }}</b>
          <small class="result" role="status" :title="update.syncedAt ? '上次检查成功 ' + update.syncedAt : ''">
            <i :class="{done:update.syncedAt && !update.checkFailed && !update.checking,failed:update.checkFailed}"></i>{{ update.statusText }}
          </small>
        </div>
        <button class="auto" :aria-checked="auto" role="switch" :aria-label="store ? '自动同步公告' : '自动检查更新'" @click="emit('auto',!auto)"
          :title="store ? '自动同步官方公告，软件由微软商店更新。' : '启动时立即检查，运行中每 5 分钟检查一次。同一版本只自动提醒一次，安装前由你确认。'">
          <span class="switch" :class="{on:auto}" aria-hidden="true"></span>
        </button>
      </div>
      <UsageChoice compact :enabled="usage" @change="emit('usage',$event)" />
    </section>
    <section class="info-list">

      <details>
        <summary><BookOutline/>开源致谢与许可<ChevronDownOutline/></summary>
        <div class="info-copy">
          <p v-if="!official">云窗桌面由社区独立维护，基于爬爬壁纸 PapaWallpaper 修改。使用独立图标和数据目录，关闭官方更新、赞赏与统计。构建日期 {{ build.buildTime || "见版本与技术信息" }}。</p>
          <p>爬爬壁纸 · PapaWallpaper 的程序代码采用 GNU 通用公共许可证第 3 版（GPL-3.0-only）。美术、朗读和第三方组件的使用范围请分别查看随附声明。</p>
          <p>视频播放 · mpv、FFmpeg 与关联组件<br>桌面界面 · WebView2、Vue、Ionicons、xicons<br>三维场景 · Three.js<br>文件与分享 · zlib、qrcode-generator</p>
          <p><b>侵权联系删除</b>　如有侵权，请通过<button type="button" class="rights-link" @click="emit('open','https://bz.yuwenjian.cc/')">爬爬壁纸官网</button>加入交流群，私信管理员，提供作品名称和权属说明。确认侵权后，我们会及时下架或删除相关内容。</p>
          <p>安装目录的 licenses 文件夹内，THIRD-PARTY.md 可查组件和作者，ASSETS.md 可查美术、音效和朗读的使用范围。</p>
        </div>
      </details>
      <details>
        <summary><HardwareChipOutline/>版本与技术信息<ChevronDownOutline/></summary>
        <div class="info-copy">
          <p><img :src="icon" width="20" height="20" alt="" class="copy-mark"> {{ appName }} v{{ version }} · {{ build.buildTime || '本地构建' }} · {{ build.commit || 'local' }}
            <button class="log" @click="emit('copy')">复制版本</button>
          </p>
          <p>静态 / 视频引擎 · Win32 WIC · libmpv D3D11<br>互动引擎 · ccwall-scene/v1</p>
          <p>内置 Wallhaven。导入和浏览第三方源会访问对应站点，收藏和设置保存在本机。</p>
          <p v-if="store">应用由 Microsoft Store 更新。自动同步公告可以单独关闭。</p>
          <p v-else-if="online">开启自动检查后，启动和进入关于页时向官网同步版本、公告及官方入口。下载和安装需你确认。关闭后可以手动同步。</p>
          <p v-if="update.syncedAt">上次检查成功　{{ update.syncedAt }}</p>
        </div>
      </details>
    </section>
  </div>
</template>

<style scoped>

.papa-about {
  --edge:var(--pref-line);--ink:var(--pref-quiet);
  --tint:var(--pref-shade);--focus:var(--pref-key);
  display:flex;flex-direction:column;container-type:inline-size;grid-column:1/-1;
  flex:0 0 auto;color:var(--text);font-size:13px;line-height:1.5;overflow-wrap:anywhere;min-width:0;
}
.papa-about :deep(button:where(:not(.usage-choice))) {cursor:pointer;font:inherit;color:inherit;background:none;border:0;padding:0}
.papa-about :deep(button:disabled){opacity:.62;cursor:default}
.papa-about :deep(:is(button,summary):focus-visible){outline:2px solid var(--focus);outline-offset:1px}
.papa-about :deep(svg){width:17px;height:17px;flex-shrink:0}
.identity {
  color:#fff;isolation:isolate;position:relative;overflow:hidden;padding:24px 27px;
  border-radius:17px;min-height:clamp(151px,27.8cqw,200px);display:flex;flex-direction:column;justify-content:center;
  background:#14578c;
}
.identity:before,.identity:after{content:"";position:absolute;inset:0;pointer-events:none;z-index:-1}
.identity:before{background:url('/wallpapers/sea-breeze-white-cat.png') right 66.5% / cover no-repeat}
.identity:after{background:linear-gradient(90deg,#063256b8 0%,#09487784 30%,#1967a239 52%,transparent 69%)}
.title,.actions,.log,.update-row,.result,.info-list summary {display:flex;align-items:center;gap:11px}
.title{flex-wrap:wrap;row-gap:2px}
.title h2{font-size:clamp(23px,4.4cqw,31px);line-height:1.25;letter-spacing:.025em;color:white;margin:0;font-weight:750;text-shadow:0 2px 8px #052e5826}
.edition{color:#f2fbff;font-size:12px;letter-spacing:.035em;margin-top:5px;white-space:pre-wrap;font-weight:500}
.papa-about .version{display:inline-flex;align-items:center;gap:5px;padding:2px 8px;background:#ffffff29;font-size:11px;line-height:1.65;border:1px solid #ffffff40;border-radius:30px;font-weight:600}
.papa-about .version:hover{background:#ffffff50}
.version svg{width:11px;height:11px}
.actions{margin-top:21px;gap:17px;flex-wrap:wrap}
.papa-about .check {display:inline-flex;justify-content:center;align-items:center;gap:6px;font-weight:700;color:#0d4778;background:white;font-size:12.5px;border-radius:24px;padding:7px 15px;line-height:1.5;box-shadow:0 3px 13px #06305225;transition:transform .16s}
.papa-about .check:hover:enabled{transform:translateY(-1px)}
.identity button:focus-visible{outline-color:white}
.papa-about .log{font-weight:600;font-size:12px;gap:3px}
.log svg{width:13px;height:13px}
.papa-about .log:hover{text-decoration:underline;text-underline-offset:4px}
.preferences{padding:6px 0 4px}
@media(max-height:625px){.preferences .update-row,.preferences :deep(button.usage-choice){padding-block:8px!important;min-height:56px!important}.identity{min-height:146px;padding-block:18px}.info-list{padding-top:5px}}
.preferences .update-row,.preferences :deep(button.usage-choice) {
  display:flex;gap:13px;align-items:center;width:100%;text-align:left;
  padding:12px 13px;min-height:64px;border:none;color:var(--text)
}
.preferences :deep(button.usage-choice:hover) {background:var(--tint);border-radius:11px}
.preferences :deep(b) {font-size:13px;line-height:1.5;font-weight:600}
.preferences :deep(small){font-size:12px;color:var(--ink);line-height:1.5;margin-top:3px;text-wrap:pretty}
.preferences :deep(.usage-choice>svg),.preferences .update-row>svg{width:19px;height:19px;color:var(--ink)}
.result{gap:7px}
.result i {width:6px;height:6px;border-radius:50%;flex:none;background:var(--dim)}
.result i.done{background:#19b28b}
.result i.failed{background:#df714b}
.papa-about .auto {margin-left:auto;display:grid;place-items:center;min-height:34px}
.auto .switch {display:inline-block;pointer-events:none}
.info-list{display:flex;flex-wrap:wrap;align-items:start;gap:3px 22px;border-top:1px solid var(--edge);padding:9px 12px 0}
.info-list details{min-width:0}
.info-list details[open]{flex:1 0 100%}
.info-list summary{cursor:pointer;padding:7px 0;list-style:none;font-weight:550;font-size:12px;gap:6px;color:var(--ink)}
.info-list summary:hover{color:var(--text)}
.info-list summary svg{height:15px;width:15px}
.info-list summary svg:last-child{width:13px;height:13px}
.info-list details[open] summary svg:last-child{transform:rotate(180deg)}
.info-copy {padding:3px 0 10px 22px;color:var(--ink);font-size:12px;line-height:1.7;user-select:text}
.copy-mark{display:inline-block;vertical-align:middle;margin-right:4px}
.info-copy p{margin:3px 0 7px}
.info-copy .log{display:inline-flex;margin-left:8px;color:var(--focus)}
.info-copy .rights-link{display:inline;padding:0;border:0;background:none;font:inherit;color:var(--focus);text-decoration:underline;text-underline-offset:2px;cursor:pointer}
@container (max-width:445px){.identity{padding:16px 14px;min-height:138px}.actions{gap:10px;margin-top:15px}.papa-about .check{padding:6px 9px}.identity:after{background:linear-gradient(90deg,#0b3356ad,#09487791 50%,transparent 86%)}.info-list{gap:3px 10px}.preferences :deep(button.usage-choice),.preferences .update-row{padding-inline:5px;gap:8px}}


</style>
