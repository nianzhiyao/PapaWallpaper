<script setup>
import { computed, reactive, ref, watch } from 'vue'
import { CloseOutline, CopyOutline, DownloadOutline, SaveOutline, CodeSlashOutline, ColorPaletteOutline, ImageOutline, TrashOutline, LinkOutline } from '@vicons/ionicons5'
import SkinDecor from './SkinDecor.vue'
import CustomSelect from './CustomSelect.vue'
import ConfigCode from './ConfigCode.vue'

import { SKINS } from '../themePets.js'

// The built-in story belongs to 沙发在家 only and is not a custom skin base.
const BASE_SKIN_OPTIONS = SKINS.filter(s => !s.palette).map(s => ({ label: s.name + '（' + s.tag + '）', value: s.key }))

const props = defineProps({
  layoutConfig: { type: Object, default: null },
  layoutTokens: { type: Object, default: null },
  open: Boolean,
  skin: { type: String, default: 'obsidian' },
  initialTab: { type: String, default: 'create' },
  editingTheme: { type: Object, default: null },
  pickedMascot: { type: String, default: '' }
})
// Only validated host configuration can style this actual dialog.
const dialogBindings = computed(()=>{
  const d=props.layoutConfig
  if(!d)return {}
  const one=(v,a,f)=>a.includes(v)?v:f
  const width=Number.isInteger(d.width)?Math.max(480,Math.min(1320,d.width)):920
  return {'data-gl-dialog-family':'themeBuilder','data-gl-dialog-nav':one(d.navigation,['left','right','top'],'top'),
    'data-gl-dialog-narrow':width<=760?'true':undefined,'data-gl-dialog-panel':one(d.panel,['stacked','split'],'split'),'data-gl-dialog-density':one(d.density,['compact','comfortable','spacious'],'comfortable'),
    style:{...(props.layoutTokens||{}),'--gl-dialog-width':width+'px'}}
})
const emit = defineEmits(['close', 'save', 'export', 'import-url', 'pick-mascot', 'toast'])

const tab = ref('create')
const importUrlOpen = ref(false)
const importUrlText = ref('')

const FONT_PRESETS = [
  { label: '系统默认无衬线', value: 'system' },
  { label: '优雅衬线杂志风', value: 'editorial' },
  { label: '圆润柔和字形', value: 'rounded' },
  { label: '极客等宽字体', value: 'mono' }
]

const TEMPLATE_JSON = {
  schema: 'ccwall-theme/v1',
  id: 'sakura-dream',
  name: '樱花微梦',
  tag: '圆润悬浮 · 自定义',
  author: '爬爬壁纸社区',
  version: '1.1.0',
  baseSkin: 'obsidian',
  layout: 'island',
  radius: { card: 20, panel: 24, button: 999 },
  bg: {
    mode: 'gradient',
    color2: '#ffdce8',
    angle: 135,
    image: '',
    blur: 0,
    opacity: 92
  },
  surface: {
    blur: 16,
    opacity: 90,
    borderWidth: 1,
    borderStyle: 'solid',
    shadow: 'soft'
  },
  font: {
    preset: 'system',
    scale: 100
  },
  cardHover: 'lift',
  light: {
    bg: '#fff7f9',
    bg2: '#ffeef3',
    panel: '#ffffff',
    panel2: '#fff2f6',
    panel3: '#ffe0ea',
    text: '#2a121c',
    sub: '#7a4459',
    accent: '#ec4899',
    accent2: '#f472b6',
    line: 'rgba(236, 72, 153, 0.22)',
    btnBg: 'linear-gradient(135deg, #f472b6, #ec4899)',
    btnFg: '#ffffff'
  },
  dark: {
    bg: '#180d14',
    bg2: '#120910',
    panel: '#261420',
    panel2: '#331b2b',
    panel3: '#45243a',
    text: '#fdf2f8',
    sub: '#e2b2cb',
    accent: '#f472b6',
    accent2: '#fb7185',
    line: 'rgba(244, 114, 182, 0.26)',
    btnBg: 'linear-gradient(135deg, #f472b6, #db2777)',
    btnFg: '#ffffff'
  },
  mascot: {
    image: '',
    title: '专属小角色',
    speech: '今天也要元气满满！'
  },
  customCss: '/* 可选安全 CSS 片段，例如卡片描边、柔光或纹理 */\n.card:hover { box-shadow: 0 18px 38px rgba(236, 72, 153, 0.28); }'
}

const form = reactive(JSON.parse(JSON.stringify(TEMPLATE_JSON)))
const colorTab = ref('light')

function resetForm(src) {
  const base = src ? JSON.parse(JSON.stringify(src)) : JSON.parse(JSON.stringify(TEMPLATE_JSON))
  if (!src) {
    base.id = 'custom-' + Math.random().toString(36).slice(2, 7)
    base.name = '我的专属主题'
  }
  Object.assign(form, base)
  form.radius = Object.assign({ card: 20, panel: 24, button: 999 }, base.radius || {})
  form.bg = Object.assign({ mode: 'solid', color2: '#ffdce8', angle: 135, image: '', blur: 0, opacity: 92 }, base.bg || {})
  form.surface = Object.assign({ blur: 16, opacity: 90, borderWidth: 1, borderStyle: 'solid', shadow: 'soft' }, base.surface || {})
  form.font = Object.assign({ preset: 'system', scale: 100 }, base.font || {})
  form.cardHover = base.cardHover || 'lift'
  form.light = Object.assign({}, TEMPLATE_JSON.light, base.light || {})
  form.dark = Object.assign({}, TEMPLATE_JSON.dark, base.dark || {})
  form.mascot = Object.assign({ image: '', title: '专属小角色', speech: '今天也要元气满满！' }, base.mascot || {})
}

function submitImportThemeUrl() {
  const u = importUrlText.value.trim()
  if (!/^https:\/\//i.test(u)) {
    emit('toast', '链接导入仅支持 https:// 开头的主题 JSON 地址', 'error')
    return
  }
  emit('import-url', u)
  importUrlText.value = ''
  importUrlOpen.value = false
}

const previewStyle = computed(() => {
  const c = curColors.value
  const bg = form.bg || {}
  const surf = form.surface || {}
  let background = c.bg
  if (bg.mode === 'gradient') {
    background = `linear-gradient(${Number(bg.angle || 135)}deg, ${c.bg}, ${bg.color2 || c.bg2 || c.accent2})`
  } else if (bg.mode === 'image' && bg.image) {
    background = `url("${bg.image}") center/cover no-repeat, ${c.bg}`
  }
  const fontMap = {
    system: '"Segoe UI Variable", "Microsoft YaHei UI", sans-serif',
    editorial: 'Georgia, "Songti SC", "SimSun", serif',
    rounded: '"PingFang SC", "YouYuan", "Microsoft YaHei UI", sans-serif',
    mono: 'Consolas, "Cascadia Mono", monospace'
  }
  const shadowMap = {
    none: 'none',
    soft: '0 8px 22px rgba(0,0,0,0.16)',
    deep: '0 16px 36px rgba(0,0,0,0.34)',
    glow: `0 0 24px ${c.accent}55`
  }
  return {
    background,
    color: c.text,
    fontFamily: fontMap[form.font?.preset || 'system'] || fontMap.system,
    fontSize: `${Math.round(12 * (Number(form.font?.scale || 100) / 100))}px`,
    '--pv-panel': c.panel,
    '--pv-panel2': c.panel2,
    '--pv-accent': c.accent,
    '--pv-accent2': c.accent2,
    '--pv-btn-fg': c.btnFg,
    '--pv-r-card': `${form.radius.card}px`,
    '--pv-r-panel': `${form.radius.panel}px`,
    '--pv-blur': `${Number(surf.blur ?? 16)}px`,
    '--pv-opacity': `${(Number(surf.opacity ?? 90) / 100).toFixed(2)}`,
    '--pv-bw': `${Number(surf.borderWidth ?? 1)}px`,
    '--pv-bs': surf.borderStyle || 'solid',
    '--pv-shadow': shadowMap[surf.shadow || 'soft'] || shadowMap.soft
  }
})

watch(() => props.open, (v) => {
  if (v) {
    tab.value = props.initialTab || 'create'
    if (tab.value !== 'code') resetForm(props.editingTheme)
  }
}, { immediate: true })
watch(() => props.pickedMascot, (img) => {
  if (img && props.open) form.mascot.image = img
})

const specPretty = computed(() => JSON.stringify(TEMPLATE_JSON, null, 2))
const curColors = computed(() => colorTab.value === 'dark' ? form.dark : form.light)
function fillStyle(v, min, max) {
  const p = Math.max(0, Math.min(100, ((Number(v) - min) / (max - min)) * 100))
  return { '--fill': p + '%' }
}

function syncBtnGradient() {
  const c = curColors.value
  c.btnBg = `linear-gradient(135deg, ${c.accent2 || c.accent}, ${c.accent})`
}

function saveTheme() {
  if (!form.name.trim()) {
    emit('toast', '请填写主题名称', 'info')
    return
  }
  const payload = JSON.parse(JSON.stringify(form))
  payload.schema = 'ccwall-theme/v1'
  emit('save', payload, props.editingTheme?.id || '')
}

function copySpec() {
  navigator.clipboard?.writeText(specPretty.value).then(() => emit('toast', '主题规范 JSON 已复制到剪贴板', 'ok'))
}

function exportTemplate() {
  emit('export', { filename: 'sakura-dream-template', content: specPretty.value })
}
</script>

<template>
  <Teleport to="body">
  <ConfigCode v-if="open && tab === 'code'" kind="theme" :value="editingTheme" direct @close="emit('close')" />
  <Transition name="modal-pop">
    <div v-if="open && tab !== 'code'" class="modal-mask" style="z-index: 145" @click.self="emit('close')">
      <div class="modal panel-modal wide theme-builder-modal" v-bind="dialogBindings">
        <div class="modal-head">
          <div>
            <h2>{{ tab === 'spec' ? '自定义主题规范与模板' : (editingTheme ? '编辑自定义主题' : '新建自定义主题') }}</h2>
            <div class="sub">开放式 ccwall-theme/v1 规范 · 支持可视化配色、悬浮岛布局与安全 CSS 片段</div>
          </div>
          <SkinDecor :skin="skin" place="modal-head" />
          <button class="modal-close" @click="emit('close')"><CloseOutline class="ico" /></button>
        </div>

        <div class="tb-tabs" style="flex-wrap:wrap">
          <button :class="{ on: tab === 'create' }" @click="tab = 'create'"><ColorPaletteOutline class="ico" />可视化创建 / 编辑</button>
          <button :class="{ on: tab === 'spec' }" @click="tab = 'spec'"><CodeSlashOutline class="ico" />主题文件规范与示例模板</button>
          <div class="grow"></div>
          <button class="btn sm" @click="importUrlOpen = !importUrlOpen"><LinkOutline class="ico" />链接导入</button>
        </div>

        <div v-if="importUrlOpen" class="url-import-bar">
          <input v-model="importUrlText" class="text-input" style="flex:1" placeholder="粘贴 HTTPS 主题 JSON 链接（https://...ccwall-theme.json）" @keydown.enter="submitImportThemeUrl" />
          <button class="btn sm primary" @click="submitImportThemeUrl">立即导入</button>
          <button class="btn sm ghost" @click="importUrlOpen = false">取消</button>
        </div>

        <div v-if="tab === 'create'" class="modal-body tb-body">
          <!-- Real-time mini UI preview card -->
          <div class="tb-live-preview" :style="previewStyle">
            <div class="tb-pv-side">
              <div class="tb-pv-dot"></div>
              <div class="tb-pv-nav on"></div>
              <div class="tb-pv-nav"></div>
              <div class="tb-pv-nav"></div>
            </div>
            <div class="tb-pv-main">
              <div class="tb-pv-top">
                <b>{{ form.name || '实时主题预览' }}</b>
                <span class="tb-pv-pill">{{ colorTab === 'dark' ? '深色' : '浅色' }} · {{ form.cardHover }}</span>
                <span class="tb-pv-btn">主按钮</span>
              </div>
              <div class="tb-pv-cards">
                <div class="tb-pv-card"></div>
                <div class="tb-pv-card"></div>
                <div class="tb-pv-card"></div>
              </div>
            </div>
          </div>

          <div class="tb-grid">
            <div class="field">
              <label>主题名称</label>
              <input v-model="form.name" class="text-input" placeholder="例如：樱花微梦" />
            </div>
            <div class="field">
              <label>主题 ID（{{ editingTheme ? '编辑时已锁定' : '英文/数字' }}）</label>
              <input v-model="form.id" class="text-input" :disabled="!!editingTheme" placeholder="sakura-dream" />
            </div>
            <div class="field">
              <label>副标题标签</label>
              <input v-model="form.tag" class="text-input" placeholder="圆润悬浮 · 自定义" />
            </div>
            <div class="field">
              <label>骨架布局</label>
              <div class="seg">
                <button :class="{ on: form.layout === 'island' }" @click="form.layout = 'island'">悬浮岛屿</button>
                <button :class="{ on: form.layout === 'flat' }" @click="form.layout = 'flat'">极简平铺</button>
              </div>
            </div>
          </div>

          <div class="field">
            <label>继承风格底盘（自动继承该皮肤的顶栏挂件、胶囊徽章与装饰气质）</label>
            <CustomSelect v-model="form.baseSkin" :options="BASE_SKIN_OPTIONS" />
          </div>

          <div class="tb-color-head">
            <b>配色方案</b>
            <div class="seg">
              <button :class="{ on: colorTab === 'light' }" @click="colorTab = 'light'">浅色配色</button>
              <button :class="{ on: colorTab === 'dark' }" @click="colorTab = 'dark'">深色配色</button>
            </div>
          </div>
          <div class="tb-colors">
            <label class="tb-color-item"><span>窗口底色</span><input type="color" v-model="curColors.bg" /></label>
            <label class="tb-color-item"><span>次级底色</span><input type="color" v-model="curColors.bg2" /></label>
            <label class="tb-color-item"><span>面板背景</span><input type="color" v-model="curColors.panel" /></label>
            <label class="tb-color-item"><span>次级面板</span><input type="color" v-model="curColors.panel2" /></label>
            <label class="tb-color-item"><span>主文字色</span><input type="color" v-model="curColors.text" /></label>
            <label class="tb-color-item"><span>主强调色</span><input type="color" v-model="curColors.accent" @input="syncBtnGradient" /></label>
            <label class="tb-color-item"><span>副强调色</span><input type="color" v-model="curColors.accent2" @input="syncBtnGradient" /></label>
            <label class="tb-color-item"><span>按钮文字</span><input type="color" v-model="curColors.btnFg" /></label>
          </div>

          <div class="tb-grid">
            <div class="field">
              <label>窗口背景模式</label>
              <div class="seg">
                <button :class="{ on: form.bg.mode === 'solid' }" @click="form.bg.mode = 'solid'">纯色</button>
                <button :class="{ on: form.bg.mode === 'gradient' }" @click="form.bg.mode = 'gradient'">渐变</button>
                <button :class="{ on: form.bg.mode === 'image' }" @click="form.bg.mode = 'image'">背景图</button>
              </div>
            </div>
            <div v-if="form.bg.mode === 'gradient'" class="field">
              <label>渐变副色与角度 <b>{{ form.bg.angle }}°</b></label>
              <div style="display:flex;gap:8px;align-items:center">
                <input type="color" v-model="form.bg.color2" />
                <input type="range" min="0" max="360" step="15" v-model.number="form.bg.angle" :style="fillStyle(form.bg.angle, 0, 360)" style="flex:1" />
              </div>
            </div>
            <div v-else-if="form.bg.mode === 'image'" class="field">
              <label>背景图 HTTPS 链接</label>
              <input v-model="form.bg.image" class="text-input" placeholder="https://example.com/bg.jpg" />
            </div>
            <div v-else class="field">
              <label>卡片悬停动效</label>
              <div class="seg">
                <button :class="{ on: form.cardHover === 'lift' }" @click="form.cardHover = 'lift'">浮起</button>
                <button :class="{ on: form.cardHover === 'glow' }" @click="form.cardHover = 'glow'">霓虹</button>
                <button :class="{ on: form.cardHover === 'tilt' }" @click="form.cardHover = 'tilt'">倾斜</button>
                <button :class="{ on: form.cardHover === 'flat' }" @click="form.cardHover = 'flat'">静态</button>
              </div>
            </div>
            <div class="field">
              <label>毛玻璃模糊 <b>{{ form.surface.blur }}px</b></label>
              <input type="range" min="0" max="36" step="2" v-model.number="form.surface.blur" :style="fillStyle(form.surface.blur, 0, 36)" />
            </div>
            <div class="field">
              <label>面板不透明度 <b>{{ form.surface.opacity }}%</b></label>
              <input type="range" min="55" max="100" step="5" v-model.number="form.surface.opacity" :style="fillStyle(form.surface.opacity, 55, 100)" />
            </div>
            <div class="field">
              <label>描边宽度 <b>{{ form.surface.borderWidth }}px</b> · 样式</label>
              <div style="display:flex;gap:8px;align-items:center">
                <input type="range" min="0" max="3" step="1" v-model.number="form.surface.borderWidth" :style="fillStyle(form.surface.borderWidth, 0, 3)" style="width:90px" />
                <div class="seg" style="flex:1">
                  <button :class="{ on: form.surface.borderStyle === 'solid' }" @click="form.surface.borderStyle = 'solid'">实线</button>
                  <button :class="{ on: form.surface.borderStyle === 'dashed' }" @click="form.surface.borderStyle = 'dashed'">虚线</button>
                  <button :class="{ on: form.surface.borderStyle === 'double' }" @click="form.surface.borderStyle = 'double'">双线</button>
                </div>
              </div>
            </div>
            <div class="field">
              <label>阴影层次</label>
              <div class="seg">
                <button :class="{ on: form.surface.shadow === 'none' }" @click="form.surface.shadow = 'none'">无</button>
                <button :class="{ on: form.surface.shadow === 'soft' }" @click="form.surface.shadow = 'soft'">柔和</button>
                <button :class="{ on: form.surface.shadow === 'deep' }" @click="form.surface.shadow = 'deep'">深邃</button>
                <button :class="{ on: form.surface.shadow === 'glow' }" @click="form.surface.shadow = 'glow'">微光</button>
              </div>
            </div>
            <div class="field">
              <label>字体风格</label>
              <CustomSelect v-model="form.font.preset" :options="FONT_PRESETS" />
            </div>
            <div class="field">
              <label>全局字号比例 <b>{{ form.font.scale }}%</b></label>
              <input type="range" min="92" max="112" step="2" v-model.number="form.font.scale" :style="fillStyle(form.font.scale, 92, 112)" />
            </div>
          </div>

          <div class="tb-grid">
            <div class="field">
              <label>卡片圆角 <b>{{ form.radius.card }}px</b></label>
              <input type="range" min="0" max="30" step="2" v-model.number="form.radius.card" :style="fillStyle(form.radius.card, 0, 30)" />
            </div>
            <div class="field">
              <label>岛屿 / 面板圆角 <b>{{ form.radius.panel }}px</b></label>
              <input type="range" min="0" max="32" step="2" v-model.number="form.radius.panel" :style="fillStyle(form.radius.panel, 0, 32)" />
            </div>
            <div class="field">
              <label>角色名牌</label>
              <input v-model="form.mascot.title" class="text-input" placeholder="专属小角色" />
            </div>
            <div class="field">
              <label>点击角色气泡台词</label>
              <input v-model="form.mascot.speech" class="text-input" placeholder="今天也要元气满满！" />
            </div>
          </div>

          <div class="field">
            <label>自定义主题角色立绘（支持透明 PNG / GIF / WebP）</label>
            <div class="row" style="gap: 8px">
              <img v-if="form.mascot.image" :src="form.mascot.image" alt="角色预览" style="width:36px;height:36px;object-fit:contain;border-radius:8px;background:var(--panel-2);border:1px solid var(--line);padding:2px" />
              <input v-model="form.mascot.image" class="text-input" style="flex:1" placeholder="点击右侧按钮选择角色图，或留空使用内置矢量角色" />
              <button class="btn sm" @click="emit('pick-mascot', form.id || 'custom')"><ImageOutline class="ico" />选择角色图（PNG/GIF）</button>
              <button v-if="form.mascot.image" class="mini-btn" title="清除角色图" @click="form.mascot.image = ''"><TrashOutline class="ico" /></button>
            </div>
          </div>

          <div class="field">
            <label>可选安全自定义 CSS（自动过滤 script / @import / javascript:）</label>
            <textarea v-model="form.customCss" class="tb-textarea" rows="3" placeholder=".card:hover { ... }"></textarea>
          </div>
        </div>

        <div v-else class="modal-body tb-body">
          <div class="hint">将下方 JSON 保存为 <b>*.ccwall-theme.json</b> 放入本地 themes 目录，或在主题工坊点击「导入主题文件」即可立即生效。所有自定义 CSS 均经过安全过滤，不执行任何脚本。</div>
          <pre class="spec-code">{{ specPretty }}</pre>
        </div>

        <div class="modal-foot" style="flex-wrap:wrap">
          <ConfigCode kind="theme" :value="tab === 'spec' ? TEMPLATE_JSON : form" :template-example="tab === 'spec'" />
          <button class="btn" @click="copySpec"><CopyOutline class="ico" />复制规范 JSON</button>
          <button class="btn" @click="exportTemplate"><DownloadOutline class="ico" />导出示例模板</button>
          <div class="grow"></div>
          <button class="btn" @click="emit('close')">取消</button>
          <button v-if="tab === 'create'" class="btn primary" @click="saveTheme"><SaveOutline class="ico" />保存并应用主题</button>
        </div>
      </div>
    </div>
  </Transition>
  </Teleport>
</template>
