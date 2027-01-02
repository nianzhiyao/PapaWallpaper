<script setup>
import { computed, ref } from 'vue'
import { CloseOutline } from '@vicons/ionicons5'
import { daily } from '../sourceAccess.js'

const props = defineProps({ source:Object, member:Boolean })
const policy = computed(() => props.source?.downloadPolicy || {})
const regular = computed(() => daily(policy.value.regularDaily))
const paid = computed(() => daily(policy.value.memberDaily))
const storageKey = 'ccwall.downloadPolicy.v1.' + props.source?.id
const read = () => {
  try { return daily(JSON.parse(localStorage.getItem(storageKey))) } catch { return null }
}
const local = ref(read())
const limit = computed(() => props.member ? paid.value : local.value ?? regular.value)
const panel = ref(), draft = ref(''), error = ref('')
function show() {
  error.value = ''
  draft.value = String(local.value ?? regular.value ?? '')
  panel.value.showModal()
}
function setLimit(reset) {
  const n = reset ? null : daily(Number(draft.value))
  if (!reset && (n == null || !/^\d+$/.test(String(draft.value)))) {
    error.value = '请输入 0 至 999999 之间的整数'
    return
  }
  try {
    if (reset) localStorage.removeItem(storageKey)
    else localStorage.setItem(storageKey,String(n))
    local.value = n
    panel.value.close()
  } catch { error.value = '当前无法保存，请稍后重试。' }
}
</script>
<template>
  <template v-if="limit != null">
    <button type="button" class="rule-label" title="查看高清下载规则，修改本机提示" @click="show">
      <span>{{ member ? '会员' : '普通用户' }}</span><i aria-hidden="true"></i>
      <span>高清每天限 <b>{{ limit }}</b> 次</span>
    </button>
    <Teleport to="body">
      <dialog ref="panel" class="rule-sheet" aria-label="高清下载规则" @click.self="panel.close()">
        <form @submit.prevent="setLimit(false)">
          <header><strong>高清下载规则</strong><button type="button" aria-label="关闭下载规则" @click="panel.close()"><CloseOutline /></button></header>
          <p>{{ source?.name }} · {{ local != null ? '本机规则提示' : '壁纸源提供' }}</p>
          <label>普通用户每日上限 <input v-model="draft" inputmode="numeric" maxlength="6" required /> 次</label>
          <p v-if="paid != null">源内会员规则为每天限 {{ paid }} 次。</p>
          <p>这里只修改画廊的文字提示。实际下载权限和今日剩余次数由壁纸源决定。</p>
          <p role="alert" v-if="error">{{ error }}</p>
          <footer><button type="button" class="btn ghost" @click="setLimit(true)">恢复默认</button><button class="btn primary">保存提示</button></footer>
        </form>
      </dialog>
    </Teleport>
  </template>
</template>
<style scoped>
.rule-label{display:inline-flex;align-items:center;gap:8px;flex:none;padding:6px 12px;border-radius:24px;background:color-mix(in srgb,var(--accent) 6%,transparent);border:1px solid var(--line-2);white-space:nowrap;color:var(--text);font:inherit;font-size:13px;cursor:pointer}
.rule-label:hover{border-color:var(--accent)}
.rule-label b{font-weight:700;font-variant-numeric:tabular-nums}
.rule-label i{display:block;width:3px;height:3px;flex:none;border-radius:50%;background:currentColor;opacity:.55}
.rule-sheet{position:fixed;inset:0;margin:auto;padding:0;border:1px solid var(--line-2);color:var(--text);background:var(--panel);box-shadow:var(--shadow);border-radius:20px;width:min(372px,90vw)}
.rule-sheet::backdrop{background:#08192e65}
form{padding:22px}
header,footer,label{display:flex;align-items:center;gap:8px}
header,footer{justify-content:space-between}
.rule-sheet header button{display:grid;place-items:center;width:28px;height:28px;border:0;border-radius:50%;color:var(--text);background:var(--panel-3)}
.rule-sheet header svg{width:16px;height:16px}
strong{font-size:17px}
p{font-size:13px;line-height:1.7;color:var(--sub);margin:10px 0 16px}
label{font-size:14px;font-weight:500}
input{margin-left:auto;font:inherit;text-align:center;width:74px;padding:7px 5px;background:var(--panel-2);border:1px solid var(--line-2);color:var(--text);border-radius:9px}
p[role=alert]{color:var(--danger)}
</style>
