<script setup>
import { ref } from 'vue'
import chair from '../assets/shafa/chair.jpg'

defineProps({ title: String, subtitle: String, linkOnly: Boolean })
const reader = ref(null)
const folded = ref(false)
function openStory() {
  reader.value.showModal()
  reader.value.scrollTop = 0
}
</script>

<template>
  <button v-if="linkOnly" type="button" class="story-link" aria-haspopup="dialog" @click="openStory">
    主题使用说明<span aria-hidden="true">›</span>
  </button>
  <section v-else class="shafa-home" :class="{ folded }" aria-label="沙发在家">
    <div class="shafa-picture">
      <img :src="chair" alt="一只白爪搭在椅边的沙发" draggable="false" />
      <svg class="trail" viewBox="0 0 150 60" aria-hidden="true">
        <defs>
          <g id="shafa-paw" fill="currentColor">
            <path d="M-11 5 Q-7 -4 0 -4 Q7 -4 11 5 C16 14 6 15 2 13 Q0 12 -2 13 C-6 15 -16 14 -11 5" />
            <ellipse cx="-13" cy="-5" rx="3.6" ry="5.5" transform="rotate(-30 -13 -5)"/>
            <ellipse cx="-5" cy="-12" rx="4" ry="6" transform="rotate(-10 -5 -12)"/>
            <ellipse cx="5" cy="-12" rx="4" ry="6" transform="rotate(10 5 -12)"/>
            <ellipse cx="13" cy="-5" rx="3.6" ry="5.5" transform="rotate(30 13 -5)"/>
          </g>
        </defs>
        <use href="#shafa-paw" transform="translate(22 42) rotate(61) scale(.72)" opacity=".55"/>
        <use href="#shafa-paw" transform="translate(73 20) rotate(72) scale(.81)" opacity=".82"/>
        <use href="#shafa-paw" transform="translate(124 38) rotate(103) scale(.92)"/>
      </svg>
    </div>
    <div class="shafa-copy">
      <strong>沙发在家</strong>
      <h1>{{ title }}</h1>
      <div class="story-intro">
        <span>把喜欢的照片和视频拖到这里。</span>
        <button type="button" class="story-link" aria-haspopup="dialog" @click="openStory">
          <svg width="15" height="15" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linejoin="round" aria-hidden="true">
            <path d="M12 6Q7 3 2 5v14q5-2 10 1 5-3 10-1V5q-5-2-10 1v14"/>
          </svg>
          主题使用说明<span aria-hidden="true">›</span>
        </button>
      </div>
      <div class="shafa-actions">
        <slot />
        <small :title="subtitle">{{ subtitle }}</small>
      </div>
    </div>
    <button type="button" class="fold-banner" :aria-expanded="!folded" @click="folded = !folded"
      :title="folded ? '展开沙发横幅' : '收起沙发横幅'" :aria-label="folded ? '展开沙发横幅' : '收起沙发横幅'">
      <svg width="16" height="16" viewBox="0 0 20 20" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true"><path d="m5 12 5-5 5 5"/></svg>
    </button>
  </section>
  <dialog ref="reader" class="shafa-reader" aria-label="沙发在家 · 主题使用说明" @click.self="reader.close()">
    <article>
      <button class="close" type="button" aria-label="关闭" @click="reader.close()">关闭</button>
      <h2>沙发在家</h2>
      <p>在「外观」里打开主题工坊，选中「沙发在家」就能预览奶白、橘色和蜜糖黄的搭配。</p>
      <p>打开「本地壁纸库」，把照片或视频拖进窗口。点一张卡片，选好铺放模式，再把它设为桌面。</p>
      <p>想多看一排壁纸，可以点横幅右上角的箭头收起横幅。再点一次就能展开。</p>
    </article>
  </dialog>
</template>
