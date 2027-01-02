<script setup>
import { computed, ref, watch } from 'vue'
import { PowerOutline, AppsOutline, ImageOutline, CheckmarkOutline } from '@vicons/ionicons5'
import ProjectPrompt from '../ProjectPrompt.vue'
import GuideTour from './GuideTour.vue'

const props = defineProps({
  preferences: { type: Object, required: true },
  icons: { default: null },
  view: String, search: Boolean, playing: Boolean, online: Boolean
})
const emit = defineEmits(['finish', 'refresh', 'step'])

// Keep numbering stable for this visit, even while the feed is loading.
const steps = []
function add(group, id, title, text, options = {}) {
  steps.push({ group, id, title, text, ...options })
}
const discover = props.view === 'discover'
const browsing = props.view !== 'creator'
add('挑选壁纸', 'discover', '探索画廊', '从这里挑选图片、视频和互动壁纸。点「下一步」跟着走，或用左上角的章节菜单直接学换主题、加壁纸源和创作。')
if (browsing && props.search) {
  add('挑选壁纸', 'search', '搜索壁纸', '按 Ctrl + K 跳到搜索框，输入关键词找壁纸。在收藏和本地库里，搜索只筛选当前列表。', { selector: '[data-gallery-search]', tool: true })
}
if (browsing) {
  add('挑选壁纸', 'preview', '预览与应用', '单击壁纸卡片看大图，在详情里调整裁剪和亮度，选择显示器。喜欢这张？双击卡片就能设为桌面。', { selector: '.main .grid .card' })
}

if (discover) {
  add('壁纸源', 'source', '切换壁纸源', '点画廊标题旁的下拉按钮，选择要浏览的图库。网络慢时，可以切回「爬爬壁纸 · 原创」，12 张内置壁纸离线也能看。', { selector: '.main .source-pill-trigger' })
}
add('壁纸源', 'sources', '管理壁纸源', '点「壁纸源」打开管理窗口。这里可以添加、测试或停用图库。启用后，回「探索画廊」点标题旁的下拉按钮切换。', { tool:true })
const sources = { panel:'sources' }
add('壁纸源', 'src-switch', '哪些图库出现在画廊里', '每个源右侧都有开关。打开后就能在画廊里选到它，关掉只会隐藏这个入口，已经保存的文件还在。', sources)
add('壁纸源', 'src-test', '加载慢，先测连接', '比如 Wallhaven 加载不出来，点「测试」查看连接情况。暂时连不上可以换到原创源，不用删除原来的配置。', sources)
add('壁纸源', 'src-new', '把文件夹当作壁纸源', '点「新建 / 编辑源」，选「本地文件夹源」。填好名称，点「浏览」选文件夹，再点「保存壁纸源」。', sources)
add('壁纸源', 'src-file', '导入源文件', '拿到可信的壁纸源配置文件，点这里选择它。导入后先检查来源、测试连接，再打开开关。', sources)
add('壁纸源', 'src-url', '从链接导入', '把可信的 HTTPS 清单或配置链接粘贴到这里。支持「临时浏览」的链接可以先看内容，点「添加为源」才会保存。', sources)

add('收藏与本地', 'favorites', '我的收藏', '点壁纸上的爱心，或右键选择「收藏这张壁纸」。以后从这里找回来。想留一份文件时，右键选「保存到本地」。')
if (browsing) {
  add('收藏与本地', 'import', '导入本地', '点这里选择电脑上的图片或视频。也可以把文件或整个文件夹拖进窗口，导入后到本地壁纸库查看。')
}
add('收藏与本地', 'library', '本地壁纸库', '点「多选」整理多张壁纸。「仅从本地库移除」会保留文件。选「移入回收站」则会移走原文件。')

add('创造模式', 'creator', '进入创造模式', '想喂锦鲤、听古诗，或者把自己的照片做成互动壁纸？点这里进入创造模式。接下来看看四个创作入口。')
const studio = { panel:'studio' }
add('创造模式', 'studio-library', '互动壁纸库', '内置场景和保存的作品都在这里。先从作品卡片点「进入试玩」体验效果，也可以点「设为桌面」直接使用。', studio)
add('创造模式', 'studio-workbench', '试玩工坊', '在预览里试着点击或移动鼠标。不同作品有各自的参数，调好效果后选显示器，点「设为桌面壁纸」。', studio)
add('创造模式', 'studio-visual', '零代码创作', '选一张底图，加上涟漪、粒子或鼠标视差，边调边看预览。点「保存作品」留在库里，或「保存并设为桌面」。', studio)
add('创造模式', 'studio-code', '代码工坊', '想做自己的互动效果，可以新建作品，编辑 HTML 和素材。点「热重载」看效果，确认后再「保存并应用」。', studio)
add('创造模式', 'studio-import', '导入互动作品', '点「导入」选择本地作品包，或用旁边的「链接导入」添加可信的互动壁纸。需要硬件或音频权限时，由你决定是否允许。', studio)
add('创造模式', 'studio-back', '回到作品库', '在工坊里点左上角返回，会先回到互动壁纸库。在库里再点一次「返回画廊」，就能继续挑壁纸。', studio)

add('更换主题', 'appearance', '外观与主题', '点侧栏的「外观」打开主题工坊。主题会改变软件界面的颜色和小伙伴，桌面上正在用的壁纸会保留。', { tool:true })
const theme = { panel:'theme' }
add('更换主题', 'theme-card', '点一下就能换肤', '在「内置主题」里点喜欢的卡片，主题会立即生效并自动保存。带勾的是当前主题，想换回去就再点原来的卡片。', { ...theme, selector:'.theme-workshop .town-card:not(.active)' })
add('更换主题', 'theme-light', '调整明暗和颜色', '在这里选浅色、深色或跟随系统，也可以按日出日落切换。下方的色块可以单独调整当前主题的配色。', theme)
add('更换主题', 'theme-new', '做一套自己的主题', '点「新建主题」设计自己的配色和圆角，或点「导入主题文件」加载主题。保存的作品可以在「我的主题」找到。', theme)
add('更换主题', 'theme-finish', '完成换肤', '选好后点「完成」回到主界面。教程只带你认识按钮，这次没有替你切换主题。', theme)

if (props.playing && browsing) {
  add('桌面与工具', 'controls', '桌面控制栏', '在底部切换壁纸，点显示器图标可给不同屏幕分配壁纸。播放视频或互动壁纸时，还能暂停和调音量。', { selector: '.capsule:not(.empty)' })
} else {
  add('桌面与工具', 'random', '随机换一张', '点星光按钮会直接换上一张壁纸。应用后，底部控制栏可以换图、暂停动态壁纸，或给多个屏幕分别设置壁纸。')
}
add('桌面与工具', 'playlist', '播放列表', '右键一张壁纸，选「加入当前播放列表」。在这里设置轮换间隔，开启自动轮换并保存，就能定时换壁纸。', { tool:true })
add('桌面与工具', 'rules', '应用规则', '希望玩游戏时暂停壁纸，开会时自动静音？把对应程序加入规则，选好动作并保存，切到该程序时就会生效。', { tool:true })
add('桌面与工具', 'diagnostics', '引擎诊断', '壁纸突然不动了？来这里查看屏幕和播放状态，先看是否因为全屏、窗口遮挡或节能规则而暂停。', { tool:true })
add('偏好设置', 'preferences', '打开设置', '点右上角的齿轮进入设置。接下来带你看每个分类，演示时会保留你的原设置。')
function tab(key, name, text) {
  add('偏好设置', 'tab-' + key, name, text, { tab: key })
}
tab('appearance', '外观与体验', '设置界面明暗、强调色和卡片预览。晚上嫌界面太亮，可以选「跟随系统」或「日出日落」。')
tab('playback', '播放与节能', '设置全屏、窗口遮挡或使用电池时是否暂停。打开「其他音频自动静音」，放音乐时壁纸就会静音。')
tab('interactive', '互动与天气', '在这里选择互动壁纸的帧率。30 帧更省电，60 帧更流畅。还可以决定鼠标在桌面空白处能否与壁纸互动。')
tab('system', '存储与系统', '分别更改下载和缓存目录，按需清理缓存或壁纸。开机自启、隐藏桌面图标和重看教程也在这里。')
tab('about', '关于与更新', props.online
  ? '在这里查看版本、公告和更新日志，或点「立即检查更新」。是否参与使用统计也可以随时更改。'
  : '在这里查看版本、更新日志、技术信息和开源许可。下一步可以按自己的习惯设置桌面。')

const chapters = [...new Set(steps.map(s => s.group))]
const index = ref(0)
function jump(name) {
  const start = steps.findIndex(s => s.group === name)
  if (start >= 0) index.value = start
}
const current = computed(() => steps[index.value])
watch(current, value => emit('step', value || null), { immediate: true })
function skip() { index.value = steps.length }

const start = ref(!!props.preferences.autostart)
const background = ref(!!props.preferences.staticBackground)
const hideChoice = ref(null)
const hidden = computed(() => hideChoice.value ?? !props.icons)
function finish() {
  const result = { autostart: start.value, staticBackground: background.value }
  // The native API still takes visibility. Never write an unread or untouched state.
  const visible = !hidden.value
  if (hideChoice.value !== null && typeof props.icons === 'boolean' && visible !== props.icons)
    result.visible = visible
  emit('finish', result)
}
</script>

<template>
  <ProjectPrompt guide :tour="!!current" title-id="first-title" @dismiss="skip">
    <GuideTour v-if="current" :step="current" :index="index" :total="steps.length" :chapters="chapters" @jump="jump"
      @next="index++" @back="index--" @skip="skip" />
    <div v-else class="first-run">
      <section class="guide-body preset">
        <div class="eyebrow">桌面预设置</div>
        <h2 id="first-title">你的桌面，按你的习惯来</h2>
        <p>以后可以在「设置 → 存储与系统」里随时调整。</p>
        <button class="option" role="switch" :aria-checked="start" aria-label="开机自启" @click="start = !start">
          <PowerOutline /><span><b>开机自启</b><small>登录 Windows 后在后台恢复上次的壁纸。</small></span><i />
        </button>
        <button v-if="typeof icons === 'boolean'" class="option" role="switch" :aria-checked="hidden" aria-label="隐藏桌面图标" @click="hideChoice = !hidden">
          <AppsOutline /><span><b>隐藏桌面图标</b><small>开启后隐藏所有桌面图标，关闭即可恢复。文件仍在原处。</small></span><i />
        </button>
        <button v-else class="option retry-icons" @click="emit('refresh')">
          <AppsOutline /><span><b>隐藏桌面图标</b><small>暂时无法读取，将保留 Windows 当前设置。</small></span>重试
        </button>
        <button class="option" role="switch" :aria-checked="background" aria-label="覆盖 Windows 桌面背景" @click="background = !background">
          <ImageOutline /><span><b>覆盖 Windows 桌面背景</b><small>开启后，应用静态壁纸会替换系统背景，退出软件后仍保留。关闭可保留原背景。</small></span><i />
        </button>
      </section>
      <footer>
        <button class="link" @click="emit('finish', {})">保留原设置</button>
        <button @click="index--">上一步</button>
        <button type="button" class="next" @click="finish"><CheckmarkOutline />保存设置</button>
      </footer>
    </div>
  </ProjectPrompt>
</template>

<style scoped>
.first-run .guide-body{padding:23px 28px 0}
.first-run .eyebrow{color:var(--warm);font-weight:650;letter-spacing:.06em;font-size:13px}
.first-run h2{margin:6px 0 10px;font-size:23px}
.first-run p{color:var(--muted);font-size:14px;line-height:1.85;margin:0}
.first-run .preset p{margin-bottom:16px}
.first-run footer{display:flex;gap:10px;align-items:center;padding:18px 28px 25px}
.first-run footer button{font-size:14px}
.first-run footer button.link{background:none;box-shadow:none;border:0;color:var(--muted);margin-right:auto;padding:5px 0;font-weight:500}
.first-run footer .next{color:white;background:#ad4518;border-color:transparent;padding-inline:20px}
.first-run svg{width:18px;height:18px;flex:none}
.first-run button.option{display:flex;text-align:left;align-items:center;width:100%;border:0;border-top:1px solid var(--edge);border-radius:0;box-shadow:none;gap:14px;padding:15px 0;background:transparent}
.first-run .option svg{color:var(--warm);width:22px;height:22px}
.first-run .option span{display:grid;gap:4px;flex:1}
.first-run .option small{font-size:13px;font-weight:400;color:var(--muted);line-height:1.55}
.first-run .option i{width:42px;height:24px;border-radius:20px;background:#92969d;display:flex;align-items:center;padding:3px;box-sizing:border-box;flex:none}
.first-run .option i:before{content:"";height:18px;width:18px;border-radius:100%;background:white;box-shadow:0 1px 3px #14141030}
.first-run .option[aria-checked="true"] i{background:#ad4518;justify-content:flex-end}
.first-run .preset + footer{border-top:1px solid var(--edge);padding-top:16px}
@media(max-width:460px){.first-run .guide-body{padding:18px 17px 0}.first-run footer{gap:5px;padding:16px}.first-run footer .next{padding-inline:10px}}
</style>
