<script setup>
import { ref, nextTick } from 'vue'
import { ArrowBackOutline } from '@vicons/ionicons5'
import ProjectPrompt from './ProjectPrompt.vue'
import PortalIcon from './PortalIcon.vue'
defineProps({ codes:Array, message:String })
defineEmits(['close'])
const channel = ref(null), failed = ref(false), loaded = ref(false)
const retry = ref(0), back = ref(), options = ref()
async function choose(code) {
  failed.value = loaded.value = false
  channel.value = code
  await nextTick()
  if (code) back.value?.focus()
  else options.value?.querySelector('button')?.focus()
}
</script>

<template>
  <ProjectPrompt title-id="support-title" label="关闭赞赏" @dismiss="$emit('close')">
    <div class="gift">
      <header>
        <PortalIcon name="support"/>
        <div>
          <h2 id="support-title">请作者喝杯奶茶</h2>
          <small>爬爬壁纸 · 赞赏</small>
        </div>
      </header>
      <section v-if="!channel" class="intro">
        <p>爬爬壁纸是一个为爱发电的免费项目。谢谢你让小猫、锦鲤和一湖烟雨住进你的桌面。</p>
        <p>开发新功能、打磨动画、修复问题都要花时间，官网服务器、壁纸存储和下载流量也有持续的开销。</p>
        <p>如果它让你每天打开电脑时多了一点好心情，欢迎请我喝杯奶茶，帮我分担一些维护费用。你愿意用它、告诉我哪里还能做得更好，也是一份支持。</p>
        <div ref="options" class="choice-row">
          <button v-for="code in codes" :key="code[0]" type="button" :class="code[0]==='微信支付'?'wx':'ali'" @click="choose(code)">
            {{ code[0] }}
          </button>
        </div>
      </section>
      <section v-else class="payment">
        <h3>{{ channel[0] }} · 爬爬壁纸</h3>
        <div class="image" aria-live="polite">
          <template v-if="failed">
            <p>图片加载失败</p>
            <button type="button" @click="failed=false; retry++">重新加载</button>
          </template>
          <template v-else>
            <span v-if="!loaded">正在加载图片…</span>
            <img v-show="loaded" :key="retry" :src="channel[1]" :alt="channel[0]+'赞赏码'" referrerpolicy="no-referrer"
              @load="loaded=true" @error="failed=true"/>
          </template>
        </div>
        <p v-if="message">{{ message }}</p>
        <button type="button" ref="back" class="back" @click="choose(null)"><ArrowBackOutline/>重新选择</button>
      </section>
      <footer v-if="!channel">赞赏完全自愿，所有功能永久免费。</footer>
    </div>
  </ProjectPrompt>
</template>

<style scoped>
.gift header{display:flex;gap:15px;align-items:center;padding:22px 49px 20px 25px;background:linear-gradient(110deg,var(--start),var(--end))}
.gift header svg{width:58px;height:58px}
.gift small{color:var(--warm);font-size:12px}
.gift section{padding:20px 26px 0}
.gift .choice-row{margin-top:18px}
.gift .choice-row .wx{background:var(--mint);border-color:color-mix(in srgb,var(--green) 21%,transparent);color:var(--green)}
.gift .choice-row .ali{background:var(--wash);border-color:color-mix(in srgb,var(--blue) 21%,transparent);color:var(--blue)}
.gift footer{text-align:center;color:var(--muted);padding:13px 18px 19px;font-size:12px}
.gift .payment{text-align:center;padding-bottom:18px}
.payment h3{margin:0 0 8px;font-size:16px;color:var(--copy)}
.payment p{font-size:13px;color:var(--muted)}
.image{margin:0 auto 12px;display:grid;justify-items:center;align-content:center;min-height:148px}
.image img{max-width:100%;width:254px;height:clamp(205px,44dvh,306px);object-fit:contain;background:white;border-radius:12px;padding:6px}
.payment button.back{color:var(--yes);background:transparent;border:0;min-height:32px;padding:2px 10px;font-size:13px}
.back svg{width:15px;height:15px}
</style>
