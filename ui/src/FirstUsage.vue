<script setup>
import ProjectPrompt from './ProjectPrompt.vue'
const emit = defineEmits(['choose'])
</script>

<template>
  <ProjectPrompt title-id="usage-title" label="关闭并暂不参与" @dismiss="emit('choose',false)">
    <div class="first-choice">
      <header>
        <small>爬爬壁纸</small>
        <h2 id="usage-title">要参与使用统计吗？</h2>
      </header>
      <section>
        <p>我们想知道有多少台设备在使用爬爬壁纸，都在用哪些版本。</p>
        <p>如果你同意，每天首次运行或更换版本时，会向官网发送随机生成的安装编号和版本号。不会发送壁纸、账号或硬件信息。</p>
        <p class="hint">所有官方版本都默认关闭统计。不参与也能使用全部功能。以后可以在「设置 → 关于与更新」里随时更改。</p>
        <div class="choice-row">
          <button type="button" @click="emit('choose',false)">暂不参与</button>
          <button type="button" @click="emit('choose',true)">参与统计</button>
        </div>
      </section>
    </div>
  </ProjectPrompt>
</template>

<style scoped>
.first-choice header{
  display:flex;flex-direction:column;justify-content:center;gap:4px;min-height:128px;padding:24px;
  color:#fff;background:linear-gradient(90deg,#01385db8,transparent 78%),url('/wallpapers/sea-breeze-white-cat.png') right 60% / cover #095f94;
}
.first-choice small{font-size:13px;font-weight:600}
.first-choice section{padding:21px 25px 24px}
.first-choice .hint{font-size:13px;color:var(--muted)}
.first-choice .choice-row{margin-top:19px}
.first-choice .choice-row button{background:var(--wash);color:var(--yes);border:1px solid color-mix(in srgb,var(--yes) 21%,transparent)}
.first-choice .choice-row button:hover{border-color:var(--yes)}
</style>
