<script setup>
import { computed, ref, watch, onBeforeUnmount, nextTick } from 'vue'
import {
  LogoWechat, LogoGithub, GridOutline, ColorPaletteOutline,
  MegaphoneOutline, RefreshOutline, ArrowUpOutline, ChatbubbleEllipsesOutline, ChevronDownOutline
} from '@vicons/ionicons5'
import PortalIcon from './PortalIcon.vue'
import SupportDialog from './SupportDialog.vue'
const props = defineProps({data:Object, origin:String, sync:Object, busy:Boolean})
defineEmits(['open','refresh'])
const active = ref(''), panel = ref(), failed = ref({}), retry = ref(0)
const expanded = ref(false), now = ref(Date.now())
let noticeTimer
function timeAt(s, fallback) {
  if (!s) return fallback
  return Date.parse(s + ':00+08:00')
}
const notice = computed(() => {
  const n = props.data?.notice
  return n?.enabled && n.title && n.body && now.value >= timeAt(n.start, -Infinity) &&
    now.value < timeAt(n.end, Infinity) ? n : null
})
function scheduleNotice() {
  clearTimeout(noticeTimer)
  now.value = Date.now()
  const n = props.data?.notice
  if (!n?.enabled) return
  const next = [n.start,n.end].map(s=>timeAt(s,0)).find(t=>t > now.value)
  if (next) noticeTimer = setTimeout(scheduleNotice, Math.min(next-now.value+40, 2147483647))
}
watch(()=>props.data?.notice, scheduleNotice, {immediate:true})
watch(()=>JSON.stringify(notice.value),()=>{ expanded.value=false })
onBeforeUnmount(()=>clearTimeout(noticeTimer))
const longNotice = computed(()=>notice.value && (notice.value.body.length > 110 || notice.value.body.split('\n').length > 3))

const qr = id => props.origin && typeof id==='string' && /^[0-9a-f]{64}$/.test(id)
  ? props.origin+'/papa/files/'+id+'.png' : ''
const group = computed(()=>/^https:\/\/qm\.qq\.com\/q\/[\w-]{4,100}$/.test(props.data?.group?.groupUrl || '') ? props.data.group : null)
const wechat = computed(()=>props.data?.wechat)
const support = computed(()=>props.data?.support?.enabled === true ? props.data.support : null)
const codes = computed(()=>[['微信支付',qr(support.value?.wechatPay)],['支付宝',qr(support.value?.alipay)]].filter(v=>v[1]))
const pictures = computed(()=>
  qr(wechat.value?.qr) ? [['微信扫一扫', qr(wechat.value.qr)]] : [])

function website(key) {
  const raw = props.data?.links?.[key]
  if (typeof raw!=='string' || !/^https:\/\/[A-Za-z0-9.-]+\.[a-zA-Z]{2,}(?:[/?#][^\s\\<>"]*)?$/.test(raw)) return null
  try {
    const u = new URL(raw)
    if (u.username || u.password || u.port || (key==='github' && u.hostname!=='github.com')) return null
    return u
  } catch { return null }
}
const entries = computed(()=>{
  const out = []
  function link(key,label,icon) {
    const u = website(key)
    if (u) out.push({key,label,icon,detail:u.hostname,url:u.href})
  }
  link('website','官方网站')
  if (group.value) out.push({key:'group',label:group.value.groupName || '官方交流群',detail:'QQ 群 '+group.value.groupId,url:group.value.groupUrl})
  if (support.value && codes.value.length) out.push({key:'support',label:'赞赏',detail:'请作者喝杯奶茶'})
  if (wechat.value?.name || qr(wechat.value?.qr)) out.push({key:'wechat',label:'微信公众号',detail:wechat.value.name || '查看二维码',icon:LogoWechat})
  link('feedback','问题反馈',ChatbubbleEllipsesOutline)
  link('github','GitHub 仓库',LogoGithub)
  link('mini','微信小程序',GridOutline)
  link('works','作者其他作品',ColorPaletteOutline)
  return out
})
watch(()=>JSON.stringify([support.value, wechat.value,props.origin]),()=>{ active.value='';failed.value={} })
async function toggle(key) {
  active.value = active.value===key ? '' : key
  failed.value = {}
  await nextTick()
  if (active.value) panel.value?.scrollIntoView({block:'nearest'})
}
</script>

<template>
  <section class="portal">
    <div class="bulletin" :class="{current:!!notice,error:sync.error,maintenance:notice?.level==='maintenance'}">
      <div class="bulletin-line">
        <MegaphoneOutline/><b>官方公告</b>
        <span v-if="notice" class="level">{{ ({maintenance:'维护',news:'新内容',info:'通知'})[notice.level] || '通知' }}</span>
        <span v-else class="message" role="status">{{ sync.error || (sync.syncing ? '正在同步…' : data ? '暂无新公告' : '点击右侧刷新，同步公告与官方入口') }}</span>
        <span v-if="sync.syncedAt" class="time">{{ sync.syncedAt }} 同步</span>
        <button @click="$emit('refresh')" :disabled="busy" aria-label="刷新公告与官方入口" title="刷新公告、官方入口和赞赏信息"><RefreshOutline/></button>
      </div>
      <article v-if="notice">
        <h3>{{ notice.title }}</h3>
        <p v-if="!longNotice || expanded">{{ notice.body }}</p>
        <p v-else>{{ Array.from(notice.body.split('\n').slice(0,3).join('\n')).slice(0,110).join('') }}…</p>
        <button v-if="longNotice" class="more" :aria-expanded="expanded" @click="expanded=!expanded">{{ expanded?'收起公告':'展开全文' }}</button>
        <small v-if="notice.end">截至 {{ notice.end.replace('T',' ') }}（北京时间）</small>
      </article>
    </div>

    <div v-if="entries.length" class="doors">
      <button v-for="item in entries" :key="item.key" class="entry" :class="[item.key,{chosen:active===item.key}]"
        :aria-haspopup="item.key==='support'?'dialog':undefined"
        :aria-expanded="item.url ? undefined : active===item.key"
        :title="item.label + ' · ' + item.detail" @click="item.url ? $emit('open',item.url) : toggle(item.key)">
        <span class="symbol">
          <component v-if="item.icon" :is="item.icon"/>
          <PortalIcon v-else class="illustration" :name="item.key"/>
        </span>
        <span class="label">{{ item.label }}</span>
        <ArrowUpOutline v-if="item.url" class="arrow"/><ChevronDownOutline v-else-if="item.key!=='support'" class="arrow"/>
      </button>
    </div>

    <SupportDialog v-if="active==='support' && support && codes.length"
      :codes="codes" :message="support.message" @close="active=''"/>
    <article v-if="active==='wechat' && wechat" ref="panel" class="reveal">
      <h3>微信公众号</h3>
      <p v-if="wechat.name">微信搜索「{{ wechat.name }}」</p>
      <div class="pictures" v-if="pictures.length">
        <figure v-for="[label,src] in pictures" :key="src+label">
          <div v-if="failed[src]" class="unavailable">图片加载失败
            <button @click="delete failed[src]; retry++">重新加载</button>
          </div>
          <img v-else :key="retry" :src="src" :alt="label+'二维码'" referrerpolicy="no-referrer" @error="failed[src]=true" />
          <figcaption>{{ label }}</figcaption>
        </figure>
      </div>
      <div class="reveal-foot">
        <button @click="toggle(active)">收起</button>
      </div>
    </article>
  </section>
</template>

<style scoped>

.portal{display:flex;flex-direction:column}
.bulletin,.reveal{border-radius:12px;padding:10px 13px;background:var(--tint)}
.bulletin{order:3}
.bulletin-line {display:flex;align-items:center;gap:9px;line-height:1.45}
.bulletin-line>b,.time{white-space:nowrap}
.bulletin-line>svg {width:18px;height:18px;color:var(--focus);margin-right:3px;transform:rotate(-10deg)}
.bulletin-line button{display:grid;place-items:center;min-width:26px;height:26px;border-radius:50%;color:var(--ink)}
.bulletin-line button:hover{background:var(--panel)}
.time,.message,.bulletin small,.reveal small{color:var(--ink);font-size:12px}
.time,.message+.time,.bulletin-line :not(.time)+button{margin-left:auto}
.message{padding-left:6px}
.time{font-size:11px;font-variant-numeric:tabular-nums}
.error .message{color:color-mix(in srgb,var(--text) 40%,#ff6254)}
.bulletin article{padding:6px 2px 4px 30px;user-select:text}
.portal h3 {font-size:15px;margin:0;font-weight:700;line-height:1.5}
.portal p{white-space:pre-line;line-height:1.65;font-size:13px;margin:4px 0;color:var(--ink)}
.level {font-size:11px;color:var(--focus);background:var(--panel);border:1px solid var(--edge);border-radius:6px;padding:1px 6px}
.maintenance .level{background:#ffdfac;color:#693303}
.bulletin .more,.reveal button {font-size:12px;font-weight:650;color:var(--focus);padding:2px 5px}
.bulletin small {display:block;margin-top:4px}
.doors {display:grid;grid-template-columns:repeat(3,minmax(0,1fr));gap:5px 0;padding:11px 0;order:1}
.doors:has(.entry:last-child:nth-child(2)){grid-template-columns:repeat(2,minmax(0,1fr))}
@container (min-width:555px){
  .doors:has(.entry:last-child:nth-child(4)),.doors:has(.entry:nth-child(7)){grid-template-columns:repeat(4,minmax(0,1fr))}
  .portal .doors:has(.entry:last-child:nth-child(4)) .entry,.portal .doors:has(.entry:nth-child(7)) .entry{gap:5px;padding-inline:3px}
  .portal .doors:has(.entry:last-child:nth-child(4)) .label,.portal .doors:has(.entry:nth-child(7)) .label{font-size:12px}
}
@container (max-width:554px) {
  .doors:has(.entry:last-child:nth-child(4)),.doors:has(.entry:last-child:nth-child(8)){grid-template-columns:repeat(2,minmax(0,1fr))}
}
@container (max-width:385px){.portal .doors{grid-template-columns:repeat(2,minmax(0,1fr))}}
.portal .entry{
  --tone:#2982cf;display:flex;align-items:center;justify-content:center;gap:7px;position:relative;
  flex:1 0 30%;min-width:0;padding:6px 8px;min-height:36px;border-radius:10px;
}
.entry.group{--tone:#7569cc}
.entry.support{--tone:#ea5471}
.entry.wechat{--tone:#1aa873}
.entry.mini,.entry.feedback{--tone:#0ba4a6}
.entry.works{--tone:#dd8442}
.entry.github{--tone:#7686a7}
.entry:hover,.entry.chosen{background:color-mix(in srgb,var(--tone) 8%,transparent)}
.doors:not(:has(.entry:nth-child(4))) .entry+.entry:before{content:"";position:absolute;height:15px;left:0;border-left:1px solid var(--edge)}
.symbol {display:grid;place-items:center;flex:none;color:color-mix(in srgb,var(--tone) 86%,var(--text))}
.symbol svg{width:18px;height:18px}
.doors .symbol svg.illustration{width:26px;height:26px}
.label{font-weight:600;font-size:12.5px;white-space:nowrap;overflow:hidden;text-overflow:ellipsis;min-width:0}
.entry .arrow{width:12px;height:12px;color:var(--ink)}
.entry:not(.support,.wechat) .arrow{transform:rotate(45deg)}
.entry.chosen .arrow{transform:rotate(180deg)}
.reveal{order:2;margin-bottom:12px}
.bulletin:first-child:last-child{margin-top:12px}


.reveal{padding:15px;text-align:center;scroll-margin:9px;background:var(--tint);user-select:text}
.reveal strong{display:block;margin:8px 0 12px}
.pictures{display:flex;flex-wrap:wrap;justify-content:center;gap:16px}
.reveal figure{margin:0;flex:0 1 206px;min-width:0}
.pictures img,.unavailable{display:block;width:100%;height:248px;border-radius:10px;background:white;object-fit:contain;border:1px solid var(--edge)}
.unavailable {background:var(--panel);display:grid;place-content:center;gap:6px}
.reveal figcaption{margin-top:6px;font-size:12px}
.reveal-foot {display:flex;align-items:center;justify-content:center;gap:9px;margin-top:10px}
@container (max-width:510px){.time{display:none}.bulletin-line button{margin-left:auto}.bulletin article{padding-left:0}.portal .entry{gap:4px;padding:5px}.entry .arrow{display:none}}
@container (max-width:385px){.portal .entry{flex-basis:42%}}
</style>
