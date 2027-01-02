<script setup>
import { webLogin, manualAuth, daily } from '../sourceAccess.js'
import SourcePolicy from './SourcePolicy.vue'
import { computed, ref, onBeforeUnmount } from 'vue'
import { OpenOutline, PersonCircleOutline, RefreshOutline, QrCodeOutline, CloseOutline } from '@vicons/ionicons5'
const props = defineProps({ source: Object, info: Object })
const emit = defineEmits(['send', 'refresh', 'clear', 'manual'])
const cfg = computed(() => props.source?.account || {})
const saved = computed(() => !!props.source?.hasAuthSaved)
const manual = computed(() => manualAuth(props.source))
const site = computed(() => webLogin(props.source))
const websiteTitle = computed(() => site.value ? '在浏览器中打开 ' + new URL(site.value).host + '，网站登录不会自动授权本应用' : '')
const hasPolicy = computed(() => {
  if (props.info.remaining != null || props.info.expired) return false
  const rule = props.source?.downloadPolicy
  return props.info.member === true ? daily(rule?.memberDaily) != null
    : daily(rule?.regularDaily) != null
})
const canAuth = computed(() => manual.value || !!cfg.value.device)
const authLabel = computed(() => manual.value ? (saved.value ? '更新凭证' : '配置凭证')
  : props.info.expired ? '重新登录' : saved.value ? '已授权' :
  cfg.value.loginRequired ? '需要登录 · 扫码' : '扫码登录')
const quota = computed(() => {
  const {remaining, limit} = props.info
  if (Number.isInteger(remaining) && remaining >= 0)
    return '高清剩余 ' + remaining + (limit >= remaining ? ' / ' + limit : '') + ' 次'
  if (props.info.expired || (cfg.value.loginRequired && !saved.value)) return ''
  if (props.info.failed) return '同步失败，点击重试'
  if (hasPolicy.value) return ''
  if (cfg.value.remainingPath) return '高清次数待查询'
  return cfg.value.memberPath && props.info.member == null ? '会员状态待查询' : ''
})
const panel = ref(), phase = ref(''), problem = ref(''), qr = ref(''), code = ref(''), seconds = ref(0)
const host = computed(() => { try { return new URL(props.source?.endpoint).host } catch { return '' } })
let ticket = '', timer
function device(op) {
  emit('send', {cmd:'source_device', id:props.source.id, ticket, op})
}
function stop() {
  clearInterval(timer)
  if (ticket) device('cancel')
  ticket = ''
  qr.value = code.value = ''
}
function close() {
  stop()
  panel.value?.close()
}
function fail(msg) {
  stop()
  problem.value = msg
  phase.value = 'error'
}
function start() {
  stop()
  ticket = crypto.randomUUID()
  phase.value = 'waiting'
  device('start')
  timer = setTimeout(() => fail('连接超时，请检查网络后重试。'), 30000)
}
function open() {
  if (manual.value) { emit('manual', props.source); return }
  phase.value = 'confirm'
  panel.value.showModal()
}
async function receive(ev) {
  if (!ticket || ev.id !== props.source.id || ev.ticket !== ticket) return
  if (ev.status === 'ok') { ticket=''; close(); return }
  if (ev.status !== 'prompt') { fail(ev.error || '暂时无法授权，请稍后重试。'); return }
  try {
    const link = new URL(ev.url)
    if (link.protocol !== 'https:' || link.host !== host.value || link.username || link.password ||
      !Number.isInteger(ev.expires) || ev.expires < 1) throw Error()
  } catch { fail('验证地址或有效期异常，已取消登录。'); return }
  phase.value = 'prompt'
  code.value = ev.code
  const end = Date.now() + ev.expires * 1000
  seconds.value = ev.expires
  clearTimeout(timer)
  timer = setInterval(() => {
    seconds.value = Math.ceil((end - Date.now()) / 1000)
    if (seconds.value <= 0) fail('验证码已过期，请重新获取。')
  }, 1000)
  try {
    const { default: makeQr } = await import('qrcode-generator')
    if (ev.ticket !== ticket) return
    const img = makeQr(0,'M')
    img.addData(ev.url)
    img.make()
    qr.value = img.createDataURL(5)
  } catch { qr.value = '' }
}
onBeforeUnmount(stop)
defineExpose({receive})
</script>

<template>
  <div v-if="site || hasPolicy || canAuth || quota || info.member != null || cfg.loginRequired" class="source-access">
    <SourcePolicy v-if="hasPolicy"
      :source="source" :member="info.member === true" />
    <button v-if="site && !cfg.device" class="access" type="button" :title="websiteTitle"
      @click="emit('send',{cmd:'open_url',url:site})"><PersonCircleOutline />{{ cfg.loginRequired ? '需要登录 · 官网登录' : '官网登录' }} <OpenOutline /></button>
    <button v-if="canAuth" class="access" type="button" @click="open">
      <PersonCircleOutline />{{ authLabel }}
    </button>
    <span v-else-if="!site && cfg.loginRequired" class="access">需登录 · 源未提供登录地址</span>
    <button v-if="quota || info.member != null" aria-label="刷新会员状态与高清次数" class="access" type="button" @click="emit('refresh')" title="向当前壁纸源刷新会员状态与可用次数">
      <strong v-if="info.member != null && !hasPolicy">{{ info.member ? '会员' : '普通用户' }}</strong>
      {{ quota }} <RefreshOutline />
    </button>
    <Teleport v-if="cfg.device && source" to="body">
      <dialog ref="panel" class="sign-in" @cancel.prevent="close" aria-label="壁纸源登录">
        <header><b>{{ source.name || source.id }}</b><button aria-label="关闭登录" type="button" @click="close"><CloseOutline /></button></header>
        <div class="domain">{{ host }}</div>
        <template v-if="phase === 'confirm'">
          <p>请先核对上方网站。扫码或在浏览器中登录，授权后会在本机保存登录状态。</p>
          <p v-if="cfg.device?.scope">申请范围 {{ cfg.device.scope }}</p>
          <button type="button" class="btn primary" @click="start"><QrCodeOutline />{{ saved ? '重新获取登录码' : '获取登录码' }}</button>
        </template>
        <p v-if="phase === 'waiting'" role="status">正在获取登录码…</p>
        <template v-if="phase === 'prompt'">
          <img v-if="qr" :src="qr" alt="扫码前往当前壁纸源的登录页" />
          <p>{{ qr ? '用手机扫码，或打开登录页' : '请在浏览器中打开登录页' }}，核对验证码</p>
          <output>{{ code }}</output><p>{{ seconds }} 秒后失效 · 请勿转发给他人</p>
          <button type="button" class="btn primary" @click="device('open')">浏览器登录 <OpenOutline /></button>
        </template>
        <template v-if="phase === 'error'"><p role="alert">{{ problem }}</p>
          <button type="button" class="btn primary" @click="start">重新获取</button>
        </template>
        <button type="button" v-if="saved && phase !== 'prompt' && phase !== 'waiting'" class="btn ghost" @click="close();emit('clear',source)">清除本机授权</button>
      </dialog>
    </Teleport>
  </div>
</template>

<style scoped>
.source-access,.access,.sign-in header{display:flex;align-items:center;gap:6px}
.source-access{flex-wrap:wrap}
.access{border:1px solid var(--line-2);border-radius:22px;padding:6px 11px;color:var(--text);font:inherit;font-size:13px;white-space:nowrap;background:color-mix(in srgb,var(--accent) 5%,transparent);font-variant-numeric:tabular-nums}
button.access:hover{border-color:var(--accent);background:color-mix(in srgb,var(--accent) 12%,transparent)}
.access svg,.sign-in svg{width:16px;height:16px;flex-shrink:0}
.access strong{font-weight:600}
.sign-in{position:fixed;inset:0;margin:auto;width:min(380px,88vw);max-height:90vh;padding:22px;border:1px solid var(--line-2);border-radius:20px;background:var(--panel);color:var(--text);box-shadow:var(--shadow);text-align:center;overflow-wrap:anywhere}
.sign-in::backdrop{background:#06152c65}
.sign-in header{justify-content:space-between;font-size:17px}
.sign-in header button{display:grid;place-items:center;width:30px;height:30px;border-radius:50%;border:0;background:var(--panel-3);color:var(--text)}
.domain{text-align:left;font-size:13px;color:var(--sub);margin:4px 0 16px}
.sign-in p{font-size:14px;color:var(--sub);line-height:1.7;margin:15px 0}
.sign-in img{width:min(220px,90%);border-radius:10px;image-rendering:pixelated}
.sign-in output{font-size:25px;letter-spacing:.1em;font-weight:700;user-select:text}
.sign-in .btn{margin:4px auto;width:100%;justify-content:center}
</style>
