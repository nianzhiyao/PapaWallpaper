<script setup>
import { computed, onBeforeUnmount, reactive, ref, watch } from 'vue'
import {
  AddOutline, CloseOutline, CloudDownloadOutline, CodeSlashOutline, CopyOutline,
  DownloadOutline, EyeOffOutline, EyeOutline, FolderOpenOutline, FolderOutline, GlobeOutline, OpenOutline,
  PulseOutline, RefreshOutline, TrashOutline, CompassOutline, LinkOutline, KeyOutline, ShieldCheckmarkOutline
} from '@vicons/ionicons5'
import SkinDecor from './SkinDecor.vue'
import ConfigCode from './ConfigCode.vue'

const props = defineProps({
  layoutConfig: { type: Object, default: null },
  layoutTokens: { type: Object, default: null },
  open: Boolean,
  skin: { type: String, default: 'obsidian' },
  edition: { type: String, default: 'public' },
  customSources: { type: Array, default: () => [] },
  disabledSources: { type: Array, default: () => [] },
  libraryCount: { type: Number, default: 0 },
  missingCount: { type: Number, default: 0 },
  downloadDir: { type: String, default: '' },
  testResult: { type: Object, default: null },
  testResultsById: { type: Object, default: () => ({}) },
  testingIds: { type: Object, default: () => ({}) },
  pickedFolder: { type: String, default: '' },
  authPromptSource: { type: Object, default: null },
  authPromptReason: { type: String, default: '' },
  savedSeq: { type: Number, default: 0 }
})

// Only validated host configuration can style this actual dialog.
const dialogBindings = computed(()=>{
  const d=props.layoutConfig
  if(!d)return {}
  const one=(v,a,f)=>a.includes(v)?v:f
  const width=Number.isInteger(d.width)?Math.max(480,Math.min(1320,d.width)):920
  return {'data-gl-dialog-family':'sources','data-gl-dialog-nav':one(d.navigation,['left','right','top'],'top'),
    'data-gl-dialog-narrow':width<=760?'true':undefined,'data-gl-dialog-panel':one(d.panel,['stacked','split'],'split'),'data-gl-dialog-density':one(d.density,['compact','comfortable','spacious'],'comfortable'),
    style:{...(props.layoutTokens||{}),'--gl-dialog-width':width+'px'}}
})
const emit = defineEmits([
  'close', 'toggle-builtin', 'save-source', 'import-source', 'import-source-url', 'preview-manifest', 'export-source',
  'test-source', 'delete-source', 'open-sources-dir', 'refresh-sources', 'pick-source-folder',
  'download-url', 'pick-folder', 'open-download-dir', 'clear-cache',
  'local-import', 'clean-missing', 'go-discover', 'toast',
  'save-creds', 'clear-creds', 'open-url', 'clear-auth-prompt'
])

const tab = ref('list') // list | create | spec
const directUrl = ref('')
const urlImportOpen = ref(false)
const urlImportInput = ref('')

// Display hints only. Native code validates parameters and the first page.
const publicLists = {
  'konachan.net/post.json': 'Konachan',
  'yande.re/post.json': 'Yande.re',
  'safebooru.org/index.php': 'Safebooru',
  'picsum.photos/v2/list': 'Picsum',
  'peapix.com/bing/feed': 'Peapix',
  'wallhaven.cc/api/v1/search': 'Wallhaven',
}
const linkHint = computed(() => {
  const route = /^https:\/\/([^/?#]+)(\/[^?#]*)/i.exec(urlImportInput.value.trim())
  if (!route) return ''
  if (/\/manifest\.json$/i.test(route[2])) return '壁纸清单'
  return publicLists[route[1].toLowerCase() + route[2]] || ''
})
function submitImportUrl(previewOnly = false) {
  const u = urlImportInput.value.trim()
  if (!/^https:\/\//i.test(u)) {
    emit('toast', '请粘贴以 https:// 开头的列表、清单或配置链接', 'error')
    return
  }
  if (previewOnly) {
    emit('preview-manifest', u)
    return
  }
  emit('import-source-url', u)
  urlImportInput.value = ''
  urlImportOpen.value = false
}

function getInlineTest(id) {
  if (!id) return null
  if (props.testingIds && props.testingIds[id]) return { loading: true, id }
  const map = props.testResultsById || {}
  return map[id] || null
}

// DPAPI Credentials Dialog state
const credsDialog = reactive({
  open: false,
  source: null,
  reason: '',
  values: {},
  showPlain: {}
})
const batch = ref(false)
const reviewing = ref(false)
const selectedIds = ref([])
const candidates = computed(() => props.customSources.filter(s =>
  s?.id && !['hao', 'bing', 'local', 'wallhaven'].includes(s.id)))
const selected = computed(() => candidates.value.filter(s => selectedIds.value.includes(s.id)))
function manageSources(on) {
  batch.value = on
  reviewing.value = false
  selectedIds.value = []
  urlImportOpen.value = false
  confirmDelId.value = ''
  clearTimeout(confirmDelTimer)
}
function confirmBatch() {
  if (!reviewing.value || !selected.value.length) return
  const ids = selected.value.map(s => s.id)
  manageSources(false)
  emit('delete-source', ids)
}
watch(() => props.customSources, () => {
  selectedIds.value = selected.value.map(s => s.id)
  reviewing.value = false
  if (!candidates.value.length) manageSources(false)
})
watch(tab, () => manageSources(false))
const confirmDelId = ref('')
let confirmDelTimer = 0
function requestDeleteSource(id) {
  if (confirmDelId.value === id) {
    confirmDelId.value = ''
    clearTimeout(confirmDelTimer)
    emit('delete-source', id)
    return
  }
  confirmDelId.value = id
  clearTimeout(confirmDelTimer)
  confirmDelTimer = setTimeout(() => { confirmDelId.value = '' }, 3000)
}
onBeforeUnmount(() => clearTimeout(confirmDelTimer))

const TEMPLATES = {
  full_spec: {
    schema: 'ccwall-source/v1',
    id: 'example-full-source',
    name: '示例开放壁纸源（全能力模板）',
    description: '包含本机 DPAPI 凭证、动态分类、动态筛选器与动态搜索的完整 ccwall-source/v1 标准模板',
    type: 'json_api',
    enabled: false,
    endpoint: 'https://api.example.invalid/v1/wallpapers?page={page}',
    method: 'GET',
    headers: {
      Accept: 'application/json',
      Referer: 'https://example.invalid/'
    },
    auth: {
      type: 'token',
      fields: [
        {
          key: 'token',
          label: 'API Token / Cookie',
          placeholder: '粘贴从官网登录后复制的凭证',
          help_url: 'https://example.invalid/account/tokens'
        }
      ],
      inject: {
        where: 'header',
        name: 'Authorization',
        template: 'Bearer {token}'
      }
    },
    categories: [
      { id: 'desktop', label: '电脑壁纸', params: { category: 'desktop' } },
      { id: 'mobile', label: '手机竖屏', params: { category: 'mobile' } },
      { id: 'live', label: '动态视频', params: { category: 'video' } }
    ],
    filters: [
      {
        key: 'sort',
        label: '排序',
        type: 'select',
        default: 'hot',
        options: [
          { value: 'hot', label: '热门精选' },
          { value: 'latest', label: '最新发布' },
          { value: 'views', label: '最多浏览' }
        ]
      },
      {
        key: 'uhd',
        label: '仅看 4K',
        type: 'toggle',
        default: false
      }
    ],
    search: {
      param: 'q',
      placeholder: '搜索示例壁纸源关键词…'
    },
    listPath: 'data.items',
    totalPath: 'data.total',
    pagesPath: 'data.totalPages',
    map: {
      id: 'id',
      title: 'title',
      thumb: 'thumbUrl',
      preview: 'fullUrl',
      video: 'videoUrl',
      width: 'width',
      height: 'height',
      fileMb: 'fileSize',
      labels: 'tags'
    }
  },
  json_api: {
    "schema": "ccwall-source/v1",
    "enabled": false,
    "auth": {
      "type": "none"
    },
    "allowHttpMedia": false,
    "id": "papa-open-demo-api",
    "name": "开放模板 · JSON API（演示）",
    "description": "仅虚构HTTPS接口，换成你有授权的真实API并测试后手动启用。",
    "type": "json_api",
    "endpoint": "https://api.example.invalid/v1/wallpapers?page={page}&q={q}",
    "method": "GET",
    "headers": {
      "Accept": "application/json"
    },
    "pagination": {
      "mode": "page",
      "size": 2,
      "startPage": 1
    },
    "search": {
      "param": "q",
      "placeholder": "搜索名称"
    },
    "listPath": "data.items",
    "totalPath": "data.total",
    "pagesPath": "data.pages",
    "map": {
      "id": "uid",
      "title": "name",
      "thumb": "media.thumb",
      "preview": "media.image",
      "video": "media.video",
      "width": "resolution.width",
      "height": "resolution.height",
      "fileMb": "sizeText",
      "labels": "tags"
    }
  },
  member_api: {
    schema: 'ccwall-source/v1',
    id: 'papa-open-demo-account',
    name: '开放模板 · 登录与额度',
    description: '无需登录即可浏览。授权后从独立接口读取会员状态和高清剩余次数。以下均为示例地址。',
    enabled: false, type: 'json_api', method: 'GET', allowHttpMedia: false,
    endpoint: 'https://gallery.example.org/images?page={page}',
    listPath: 'data.items', totalPath: 'data.total', pagesPath: 'data.pages',
    map: { id: 'id', title: 'title', thumb: 'thumb', preview: 'preview', width: 'width', height: 'height' },
    downloadPolicy: { regularDaily: 1, memberDaily: 10 },
    account: {
      loginRequired: false, remainingPath: 'data.left', limitPath: 'data.limit', memberPath: 'data.member',
      statusUrl: 'https://gallery.example.org/me',
      device: {
        clientId: 'example-client',
        deviceUrl: 'https://gallery.example.org/device',
        tokenUrl: 'https://gallery.example.org/token'
      }
    }
  },
  json_feed: {
    "schema": "ccwall-source/v1",
    "enabled": false,
    "auth": {
      "type": "none"
    },
    "allowHttpMedia": false,
    "id": "papa-open-demo-index",
    "name": "开放模板 · 静态 JSON 索引（演示）",
    "description": "固定 HTTPS JSON 索引：先替换演示地址并测试，支持静态索引本地分页。",
    "type": "json_feed",
    "endpoint": "https://example.invalid/wallpapers-index.json",
    "method": "GET",
    "headers": {
      "Accept": "application/json"
    },
    "listPath": "items",
    "pagination": {
      "mode": "local",
      "size": 24,
      "startPage": 1
    },
    "map": {
      "id": "id",
      "title": "title",
      "thumb": "thumb",
      "preview": "preview",
      "video": "video",
      "width": "rw",
      "height": "rh",
      "labels": "labels"
    }
  },
  local_folder: {
    "schema": "ccwall-source/v1",
    "enabled": false,
    "auth": {
      "type": "none"
    },
    "allowHttpMedia": false,
    "id": "papa-open-demo-local",
    "name": "开放模板 · 本地原创演示",
    "description": "只扫描你选定的本地有权使用的目录。编辑 folder 为已存在的非保护文件夹。",
    "type": "local_folder",
    "folder": ""
  },
  html_list: {
    "schema": "ccwall-source/v1",
    "id": "example-html-gallery",
    "name": "HTML 图库网页源（静态列表 + 可选详情页）",
    "description": "示例仅适用于可直接访问的静态 HTML，使用支持的基础选择器。请替换占位网址及字段；详情页示例按列表原始 ID 拼接已知 HTTPS 路径，不执行网页 JavaScript。",
    "type": "html",
    "enabled": false,
    "allowHttpMedia": false,
    "auth": {
      "type": "none"
    },
    "charset": "auto",
    "endpoint": "https://gallery.example.invalid/list/page-{page}.html",
    "itemSelector": ".wallpaper-grid > article.card",
    "map": {
      "id": "a.card-link@data-id",
      "title": "img.cover@alt",
      "thumb": {
        "selector": "img.cover",
        "attr": [
          "srcset",
          "data-src",
          "src"
        ]
      },
      "pageUrl": "a.card-link@href"
    },
    "pagination": {
      "mode": "nextlink",
      "nextLinkSelector": "a.pagination-next",
      "nextLinkAttr": "href"
    },
    "detail": {
      "template": "https://gallery.example.invalid/detail/{id}.html",
      "type": "html",
      "whenMissing": true,
      "concurrency": 2,
      "map": {
        "preview": {
          "selector": ".full-image img",
          "attr": [
            "data-original",
            "srcset",
            "src"
          ]
        },
        "resolution": ".meta-res@text"
      }
    }
  },
  pipe_decrypt: {
    schema: 'ccwall-source/v1',
    id: 'example-signed-api',
    name: '声明式管道与解密 API 源（POST + AES-CBC）',
    description: '零脚本实现 POST 请求体模板、多级字段管道转换、MD5 派生密钥与 AES-CBC 响应体解密',
    type: 'json_api',
    enabled: false,
    endpoint: 'https://api.example.invalid/v2/list',
    method: 'POST',
    contentType: 'application/json',
    bodyTemplate: '{"page":{page},"keyword":"{q}"}',
    pagination: {
      mode: 'page',
      startPage: 1,
      size: 20
    },
    allowHttpMedia: false,
    listPath: 'data.records',
    pagesPath: 'data.totalPages',
    map: {
      id: 'id',
      title: 'title | trim | default:4K 精选壁纸',
      thumb: 'thumbPath | urlJoin:https://cdn.example.invalid/',
      preview: {
        path: 'encryptedUrl',
        pipe: [
          { op: 'base64Decode' },
          { op: 'aesCbcDecrypt', keyFrom: 'provider | repeat:16 | slice:-16', ivFrom: 'provider | md5 | slice:8:24' }
        ]
      }
    }
  },
  rss_feed: {
    schema: 'ccwall-source/v1',
    id: 'example-rss-feed',
    name: 'RSS / Atom 图床订阅源',
    description: '零配置解析标准 RSS 2.0 或 Atom 订阅中的 enclosure、media:content 与首图链接',
    type: 'feed',
    enabled: false,
    endpoint: 'https://feeds.example.invalid/wallpapers.xml'
  }
}

const specType = ref('json_api')
const accountResponses = {
  'GET /images?page=1': { data: { total: 1, pages: 1, items: [{
    id: 'sunrise', title: '初日', width: 3840, height: 2160,
    thumb: 'https://gallery.example.org/thumb.jpg', preview: 'https://gallery.example.org/sunrise.jpg'
  }] } },
  'GET /me': { data: { member: true, left: 0, limit: 10 } }
}
const form = reactive(JSON.parse(JSON.stringify(TEMPLATES.json_api)))
const rawJsonMode = ref(false)
const rawJsonText = ref('')
const codeDraft = computed(() => {
  if (!rawJsonMode.value) return form
  try { return JSON.parse(rawJsonText.value) } catch { return null }
})

let editingSourceId = ''
function startNew(type = 'json_api') {
  editingSourceId = ''
  const tpl = JSON.parse(JSON.stringify(TEMPLATES[type] || TEMPLATES.json_api))
  tpl.id = 'src-' + Math.random().toString(36).slice(2, 7)
  for (const k of Object.keys(form)) delete form[k]
  Object.assign(form, tpl)
  form.map = Object.assign({ id: 'id', title: 'title', thumb: 'thumb', preview: 'preview', video: 'video', width: 'rw', height: 'rh', fileMb: 'fileMb', labels: 'labels' }, tpl.map || {})
  rawJsonText.value = JSON.stringify(tpl, null, 2)
  rawJsonMode.value = !['json_api', 'json_feed', 'local_folder'].includes(type)
  tab.value = 'create'
}

function changeFormType(type) {
  if (form.type === type) return
  const identity = { id: form.id, name: form.name, description: form.description }
  const tpl = JSON.parse(JSON.stringify(TEMPLATES[type] || TEMPLATES.json_api))
  for (const k of Object.keys(form)) delete form[k]
  Object.assign(form, tpl, identity)
  form.map = Object.assign({ id: 'id', title: 'title', thumb: 'thumb', preview: 'preview', video: 'video', width: 'rw', height: 'rh', fileMb: 'fileMb', labels: 'labels' }, tpl.map || {})
  form.enabled = false
  rawJsonText.value = JSON.stringify(form, null, 2)
}

function editSource(s) {
  editingSourceId = s.id
  const copy = JSON.parse(JSON.stringify(s))
  delete copy.hasAuthSaved
  for (const k of Object.keys(form)) delete form[k]
  Object.assign(form, TEMPLATES[copy.type] || TEMPLATES.json_api, copy)
  // Editing an existing source must not silently opt into a new pagination mode.
  if (!Object.prototype.hasOwnProperty.call(copy, 'pagination')) delete form.pagination
  form.map = Object.assign({ id: 'id', title: 'title', thumb: 'thumb', preview: 'preview', video: 'video', width: 'rw', height: 'rh', fileMb: 'fileMb', labels: 'labels' }, copy.map || {})
  rawJsonText.value = JSON.stringify(copy, null, 2)
  rawJsonMode.value = !!(copy.account || copy.downloadPolicy || copy.loginUrl || copy.login_url ||
    copy.auth?.loginUrl || copy.auth?.login_url || (copy.auth && copy.auth.type !== 'none') || copy.categories ||
    copy.filters || !['json_api', 'json_feed', 'local_folder'].includes(copy.type))
  tab.value = 'create'
}

function isBuiltinOn(id) {
  return !(props.disabledSources || []).includes(id)
}

function sourceNeedsAuth(s) {
  return !!(s && s.auth && s.auth.type && s.auth.type !== 'none')
}

function openCredsDialog(src, reason = '') {
  if (!src) return
  credsDialog.source = src
  credsDialog.reason = reason
  credsDialog.values = {}
  credsDialog.showPlain = {}
  const fields = (src.auth && Array.isArray(src.auth.fields)) ? src.auth.fields : []
  for (const f of fields) {
    if (f && f.key) {
      credsDialog.values[f.key] = ''
      credsDialog.showPlain[f.key] = false
    }
  }
  credsDialog.open = true
}

function closeCredsDialog() {
  credsDialog.open = false
  credsDialog.source = null
  credsDialog.reason = ''
  credsDialog.values = {}
  credsDialog.showPlain = {}
  emit('clear-auth-prompt')
}

function submitCreds() {
  if (!credsDialog.source) return
  const payload = {}
  let any = false
  for (const [k, v] of Object.entries(credsDialog.values)) {
    const tv = String(v || '').trim()
    if (tv) { payload[k] = tv; any = true }
  }
  if (!any) {
    emit('toast', '请先粘贴从官网复制的凭证内容', 'info')
    return
  }
  emit('save-creds', { id: credsDialog.source.id, fields: payload })
  closeCredsDialog()
}

function clearCreds(src) {
  if (!src || !src.id) return
  emit('clear-creds', { id: src.id })
  if (credsDialog.open && credsDialog.source && credsDialog.source.id === src.id) {
    closeCredsDialog()
  }
}

function switchToRawMode() {
  if (rawJsonMode.value) return
  rawJsonText.value = JSON.stringify(form, null, 2)
  rawJsonMode.value = true
}

function switchToVisualMode() {
  if (!rawJsonMode.value) return
  try {
    const parsed = JSON.parse(rawJsonText.value || '{}')
    if (!parsed || typeof parsed !== 'object') throw new Error('invalid')
    delete parsed.hasAuthSaved
    for (const k of Object.keys(form)) delete form[k]
    Object.assign(form, TEMPLATES[parsed.type] || TEMPLATES.json_api, parsed)
    // Editing an existing source must not silently opt into a new pagination mode.
    if (!Object.prototype.hasOwnProperty.call(parsed, 'pagination')) delete form.pagination
    form.map = Object.assign({ id: 'id', title: 'title', thumb: 'thumb', preview: 'preview', video: 'video', width: 'rw', height: 'rh', fileMb: 'fileMb', labels: 'labels' }, parsed.map || {})
    rawJsonMode.value = false
  } catch (e) {
    emit('toast', '当前 JSON 存在语法错误，请修正后再切换回可视化表单', 'error')
  }
}

function saveForm() {
  if (rawJsonMode.value) {
    try {
      const parsed = JSON.parse(rawJsonText.value || '{}')
      delete parsed.hasAuthSaved
      parsed.schema = 'ccwall-source/v1'
      emit('save-source', parsed, editingSourceId)
    } catch (e) {
      emit('toast', 'JSON 语法错误，请检查格式后重试', 'error')
    }
    return
  }
  if (!form.name.trim()) { emit('toast', '请填写壁纸源名称', 'info'); return }
  if (form.type === 'local_folder' && !String(form.folder || '').trim()) { emit('toast', '请选择本地文件夹路径', 'info'); return }
  if (form.type !== 'local_folder' && !/^https:\/\//i.test(String(form.endpoint || '').trim())) { emit('toast', 'endpoint 必须以 https:// 开头', 'error'); return }
  const payload = JSON.parse(JSON.stringify(form))
  delete payload.hasAuthSaved
  payload.schema = 'ccwall-source/v1'
  emit('save-source', payload, editingSourceId)
}

function exportCleanSource(s) {
  const clean = JSON.parse(JSON.stringify(s))
  delete clean.hasAuthSaved
  emit('export-source', { filename: clean.id, content: JSON.stringify(clean, null, 2) })
}

function exportWallhavenSource() {
  const clean = {
    schema: 'ccwall-source/v1',
    id: 'wallhaven-4k',
    name: 'Wallhaven 4K',
    description: 'Wallhaven 公开 4K 公共壁纸库（免登录关键词搜索与精选分页）',
    type: 'json_api',
    enabled: true,
    endpoint: 'https://wallhaven.cc/api/v1/search?purity=100&page={page}',
    pageParam: 'page',
    search: { param: 'q', placeholder: '输入关键词搜 4K 壁纸…' },
    itemsPath: 'data',
    totalPagesPath: 'meta.last_page',
    fields: {
      id: 'id',
      title: 'category',
      thumb: 'thumbs.large',
      preview: 'path',
      width: 'dimension_x',
      height: 'dimension_y',
      pageUrl: 'url'
    }
  }
  emit('export-source', { filename: 'wallhaven-4k', content: JSON.stringify(clean, null, 2) })
}

function exportAllSources() {
  const list = []
  for (const s of (props.customSources || [])) {
    if (!s || typeof s !== 'object') continue
    const c = JSON.parse(JSON.stringify(s))
    delete c.hasAuthSaved
    list.push(c)
  }
  if (!list.length) {
    list.push({
      schema: 'ccwall-source/v1',
      id: 'wallhaven-4k',
      name: 'Wallhaven 4K',
      description: 'Wallhaven 公开 4K 公共壁纸库',
      type: 'json_api',
      enabled: true,
      endpoint: 'https://wallhaven.cc/api/v1/search?purity=100&page={page}',
      pageParam: 'page',
      search: { param: 'q', placeholder: '输入关键词搜 4K 壁纸…' },
      itemsPath: 'data',
      totalPagesPath: 'meta.last_page',
      fields: { id: 'id', title: 'category', thumb: 'thumbs.large', preview: 'path', width: 'dimension_x', height: 'dimension_y', pageUrl: 'url' }
    })
  }
  const bundle = {
    schema: 'ccwall-source-bundle/v1',
    exportedAt: new Date().toISOString(),
    count: list.length,
    sources: list
  }
  emit('export-source', { filename: 'all-wallpaper-sources', content: JSON.stringify(bundle, null, 2) })
}

function toggleCustomEnabled(s) {
  const next = JSON.parse(JSON.stringify(s))
  delete next.hasAuthSaved
  next.enabled = next.enabled === false
  emit('save-source', next, s.id)
}

function submitDirectUrl() {
  const u = directUrl.value.trim()
  if (!/^https:\/\//i.test(u)) { emit('toast', '请输入 https:// 直链地址', 'info'); return }
  emit('download-url', { url: u })
  directUrl.value = ''
}

const specPretty = computed(() => JSON.stringify(TEMPLATES[specType.value], null, 2))
function copySpec() {
  navigator.clipboard?.writeText(specPretty.value).then(() => emit('toast', 'ccwall-source/v1 标准模板 JSON 已复制', 'ok'))
}
function exportSpec() {
  emit('export-source', { filename: TEMPLATES[specType.value].id, content: specPretty.value })
}

watch(() => props.pickedFolder, (p) => {
  if (p && tab.value === 'create') form.folder = p
})
watch(() => props.open, (v) => {
  manageSources(false)
  if (v) { tab.value = 'list'; confirmDelId.value = '' }
  else { urlImportOpen.value = false; urlImportInput.value = '' }
})
watch(() => props.savedSeq, () => {
  if (tab.value === 'create') tab.value = 'list'
})
watch(() => props.authPromptSource, (src) => {
  if (src && sourceNeedsAuth(src)) {
    openCredsDialog(src, props.authPromptReason || '')
  }
}, { immediate: true })
</script>

<template>
  <Transition name="modal-pop">
    <div v-if="open" class="modal-mask" @click.self="emit('close')">
      <div class="modal panel-modal wide sources-modal" v-bind="dialogBindings">
        <div class="modal-head">
          <div>
            <h2>壁纸源生态中心</h2>
            <div class="sub">
              公开版 · 开放 ccwall-source/v1 规范 · 支持本机 DPAPI 凭证与动态分类筛选
            </div>
          </div>
          <SkinDecor :skin="skin" place="modal-head" />
          <button class="modal-close" @click="emit('close')"><CloseOutline class="ico" /></button>
        </div>

        <div v-if="!batch" class="tb-tabs" style="flex-wrap:wrap">
          <button :class="{ on: tab === 'list' }" @click="tab = 'list'"><GlobeOutline class="ico" />壁纸源管理</button>
          <button data-tour="src-new" :class="{ on: tab === 'create' }" @click="tab = 'create'"><AddOutline class="ico" />新建 / 编辑源</button>
          <button :class="{ on: tab === 'spec' }" @click="tab = 'spec'"><CodeSlashOutline class="ico" />开放源规范与模板</button>
          <div class="grow"></div>
          <button data-tour="src-file" class="btn sm" @click="emit('import-source')"><DownloadOutline class="ico" />导入源文件</button>
          <button data-tour="src-url" class="btn sm" @click="urlImportOpen = !urlImportOpen"><LinkOutline class="ico" />链接导入</button>
          <button class="btn sm" title="一键导出全部壁纸源为纯净 JSON（不含个人凭证）" @click="exportAllSources"><DownloadOutline class="ico" />导出全部源</button>
          <button class="btn sm" @click="emit('open-sources-dir')"><OpenOutline class="ico" />源目录</button>
          <button class="btn sm" title="刷新本地壁纸源目录" @click="emit('refresh-sources')"><RefreshOutline class="ico" />刷新</button>
        </div>

        <div v-if="urlImportOpen" class="url-import-bar" style="flex-wrap:wrap">
          <div class="link-import-hint" style="flex-basis:100%;font-size:12px;line-height:1.5" aria-live="polite">
            <template v-if="linkHint"><strong>{{ linkHint }}</strong> · 回车临时浏览，只有点击「添加为源」才会保存。</template>
            <template v-else>支持清单、源配置和部分公开图片接口。带 {page} 的链接可直接粘贴。</template>
          </div>
          <input v-model="urlImportInput" class="text-input" style="flex:1 1 240px;min-width:0" aria-label="壁纸链接" placeholder="粘贴 HTTPS 图片接口、清单或源配置链接" @keydown.enter.prevent="submitImportUrl(!!linkHint)" />
          <button v-if="linkHint" class="btn sm primary" title="在画廊临时打开，不保存到壁纸源" @click="submitImportUrl(true)"><CompassOutline class="ico" />临时浏览</button>
          <button class="btn sm" :class="{primary:!linkHint}" @click="submitImportUrl(false)"><CloudDownloadOutline class="ico" />{{ linkHint ? '添加为源' : '立即导入' }}</button>
          <button class="btn sm ghost" @click="urlImportOpen = false">取消</button>
        </div>

        <!-- TAB 1: LIST -->
        <div v-if="batch" class="bulk-actions" role="group" aria-label="批量管理自定义壁纸源">
          <strong aria-live="polite">{{ reviewing ? '确认删除' : '已选' }} {{ selected.length }} 个自定义源</strong>
          <div class="batch-actions" v-if="!reviewing">
            <button class="btn sm" @click="selectedIds = selected.length === candidates.length ? [] : candidates.map(s => s.id)">{{ selected.length === candidates.length ? '取消全选' : '全选' }}</button>
            <button class="btn sm" @click="manageSources(false)">取消</button>
            <button class="btn sm bulk-remove" :disabled="!selected.length" @click="reviewing = true"><TrashOutline class="ico" />删除选中</button>
          </div>
          <div class="batch-actions" v-else>
            <button class="btn sm" @click="reviewing = false">返回修改</button>
            <button class="btn sm bulk-remove" @click="confirmBatch">确认删除 {{ selected.length }} 项</button>
          </div>
          <div class="batch-note" v-if="reviewing">将删除下列源的配置和本机登录凭证，无法撤销。已下载的壁纸、收藏和本地文件夹都会保留。</div>
        </div>
        <div v-if="tab === 'list'" :key="reviewing ? 'review' : batch ? 'batch' : 'normal'" class="modal-body src-body">
          <template v-if="!batch">
          <div class="src-section-lbl">内置壁纸源</div>
          <div class="src-list">
            <div class="source-card-wrap">
              <div class="source-card">
                <img class="source-ico" src="/wallpapers/shafa-summer.png" alt="" style="object-fit:cover" />
                <div class="source-meta">
                  <div class="source-title-row"><b>爬爬壁纸 · 原创（默认源）</b></div>
                  <span class="source-desc">12 张内置原画，离线可用。只在你主动保存时加入本地库。</span>
                </div>
                <button data-tour="src-switch" type="button" class="switch" role="switch" aria-label="爬爬原创" :aria-checked="isBuiltinOn('builtin:original')" :class="{on:isBuiltinOn('builtin:original')}" @click="emit('toggle-builtin','builtin:original')"></button>
              </div>
            </div>
            <div class="source-card-wrap">
              <div class="source-card">
                <div class="source-ico" style="background: linear-gradient(140deg, #0ea5e9, #2563eb)"><GlobeOutline class="ico" /></div>
                <div class="source-meta">
                  <div class="source-title-row"><b>Wallhaven 4K 公共壁纸库</b></div>
                  <span class="source-desc">公开 API 关键词秒搜、4K 原图直出，稳定免登录。</span>
                </div>
                <button data-tour="src-test" class="btn sm" :disabled="!!(testingIds && testingIds['wallhaven'])" @click="emit('test-source', { id: 'wallhaven', name: 'Wallhaven' })"><PulseOutline class="ico" />{{ testingIds && testingIds['wallhaven'] ? '测试中…' : '测试' }}</button>
                <button class="btn sm" title="导出标准 ccwall-source/v1 配置文件" @click="exportWallhavenSource"><DownloadOutline class="ico" />导出</button>
                <div class="switch" :class="{ on: isBuiltinOn('wallhaven') }" @click="emit('toggle-builtin', 'wallhaven')"></div>
              </div>
              <div v-if="getInlineTest('wallhaven')" class="src-inline-test" :class="getInlineTest('wallhaven').loading ? 'loading' : (getInlineTest('wallhaven').ok ? 'ok' : 'bad')">
                <template v-if="getInlineTest('wallhaven').loading">正在测试连接与解析规则…</template>
                <template v-else-if="getInlineTest('wallhaven').ok">
                  ✓ 解析成功 · {{ getInlineTest('wallhaven').count }} 条 · {{ getInlineTest('wallhaven').elapsedMs || 0 }} ms
                  <span v-if="getInlineTest('wallhaven').samples?.length"> · 示例：{{ getInlineTest('wallhaven').samples.slice(0, 2).join(' / ') }}</span>
                </template>
                <template v-else>✕ {{ getInlineTest('wallhaven').error || '连接失败' }}</template>
              </div>
            </div>

          </div>

          <div class="src-section-lbl source-manage-head" style="margin-top: 4px">
            <span>自定义壁纸源（{{ customSources.length }}）</span>
            <div class="batch-actions">
              <button v-if="candidates.length" class="btn sm manage-many" @click="manageSources(true)">批量管理</button>
              <button class="btn sm" @click="startNew('json_api')"><AddOutline class="ico" />可视化新建</button>
            </div>
          </div>
          </template>
          <div v-if="!customSources.length" class="accent-locked-tip">
            还没有自定义壁纸源。点击上方「导入源文件」「链接导入」或「开放源规范与模板」，可接入 JSON API、HTML 网页、RSS 和管道解密源。粘贴支持的图片接口或 manifest.json 链接后按回车即可临时浏览。
          </div>
          <div v-else-if="batch" class="src-list" aria-label="自定义源选择列表">
            <label v-for="s in (reviewing ? selected : candidates)" :key="s.id"
              class="source-card batch-row" :class="{ 'is-selected': selectedIds.includes(s.id), 'in-review': reviewing }">
              <input v-if="!reviewing" type="checkbox" v-model="selectedIds" :value="s.id" :aria-label="'选择 ' + s.name" />
              <div class="source-meta"><b>{{ s.name }}</b><span>{{ s.id }}</span></div>
              <span v-if="s.hasAuthSaved" class="tag">有本机凭证</span>
              <span class="tag">{{ s.enabled === false ? '已停用' : '已启用' }}</span>
            </label>
          </div>
          <div v-else class="src-list">
            <div v-for="s in customSources" :key="s.id" class="source-card-wrap">
              <div class="source-card custom-source-card">
                <div class="source-ico" style="background: linear-gradient(140deg, #f59e0b, #ea580c)">
                  <FolderOpenOutline v-if="s.type === 'local_folder'" class="ico" />
                  <CodeSlashOutline v-else class="ico" />
                </div>
                <div class="source-meta">
                  <div class="source-title-row">
                    <b>{{ s.name }}</b>
                    <span class="tag">{{ s.type }}</span>
                    <span v-if="s.account?.device" class="tag" :class="s.hasAuthSaved ? 'tag-ok' : 'tag-warn'">
                      {{ s.hasAuthSaved ? '已授权' : s.account.loginRequired ? '需登录 · 在画廊扫码' : '可在画廊扫码' }}
                    </span>
                    <span v-if="sourceNeedsAuth(s)" class="tag" :class="s.hasAuthSaved ? 'tag-ok' : 'tag-warn'">
                      {{ s.hasAuthSaved ? '已存本机凭证' : '需配置凭证' }}
                    </span>
                  </div>
                  <span class="source-desc">{{ s.description || s.endpoint || s.folder }}</span>
                </div>
                <ConfigCode kind="source" :value="s" />
                <button v-if="sourceNeedsAuth(s)" class="btn sm" @click="openCredsDialog(s)"><KeyOutline class="ico" />凭证</button>
                <button v-if="(sourceNeedsAuth(s) || s.account?.device) && s.hasAuthSaved" class="btn sm ghost" title="清除本机加密凭证" @click="clearCreds(s)">清凭证</button>
                <button class="btn sm" :disabled="!!(testingIds && testingIds[s.id])" @click="emit('test-source', s)"><PulseOutline class="ico" />{{ testingIds && testingIds[s.id] ? '测试中…' : '测试' }}</button>
                <button class="btn sm" @click="editSource(s)">编辑</button>
                <button class="btn sm" title="导出纯净源文件（不含任何凭证）" @click="exportCleanSource(s)">导出</button>
                <button class="mini-btn" :class="{ 'confirm-del': confirmDelId === s.id }" :title="confirmDelId === s.id ? '再次点击确认删除' : '删除源'" @click="requestDeleteSource(s.id)">
                  <span v-if="confirmDelId === s.id">确认删除？</span>
                  <TrashOutline v-else class="ico" />
                </button>
                <div class="switch" :class="{ on: s.enabled !== false }" @click="toggleCustomEnabled(s)"></div>
              </div>
              <div v-if="getInlineTest(s.id)" class="src-inline-test" :class="getInlineTest(s.id).loading ? 'loading' : (getInlineTest(s.id).ok ? 'ok' : 'bad')">
                <template v-if="getInlineTest(s.id).loading">正在测试连接与解析规则…</template>
                <template v-else-if="getInlineTest(s.id).ok">
                  ✓ 解析成功 · {{ getInlineTest(s.id).count }} 条 · {{ getInlineTest(s.id).elapsedMs || 0 }} ms
                  <span v-if="getInlineTest(s.id).samples?.length"> · 示例：{{ getInlineTest(s.id).samples.slice(0, 2).join(' / ') }}</span>
                </template>
                <template v-else>
                  <span>✕ {{ getInlineTest(s.id).error || '连接失败' }}</span>
                  <button v-if="getInlineTest(s.id).authFailed && sourceNeedsAuth(s)" class="btn sm" style="margin-left:auto" @click="openCredsDialog(s, getInlineTest(s.id).error)">去配置凭证</button>
                </template>
              </div>
            </div>
          </div>

          <template v-if="!batch">
          <div class="src-section-lbl" style="margin-top: 4px">直链下载与本地库</div>
          <div class="row">
            <input v-model="directUrl" class="text-input" style="flex:1" placeholder="粘贴图片或视频 HTTPS 直链 URL（https://...）一键下载到本地库…" @keydown.enter="submitDirectUrl" />
            <button class="btn sm primary" @click="submitDirectUrl"><LinkOutline class="ico" />直链下载</button>
          </div>
          <div class="row">
            <div class="lbl">
              <b>本地壁纸库（{{ libraryCount }} 张）</b>
              <span>下载目录：{{ downloadDir || '未设置' }}</span>
            </div>
            <button v-if="missingCount > 0" class="btn sm danger" @click="emit('clean-missing')">清理 {{ missingCount }} 条失效记录</button>
            <button class="btn sm" @click="emit('pick-folder')"><FolderOutline class="ico" />更改目录</button>
            <button class="btn sm" @click="emit('open-download-dir')"><OpenOutline class="ico" />打开</button>
            <button class="btn sm danger" @click="emit('clear-cache')"><TrashOutline class="ico" />清缓存</button>
          </div>
          </template>
        </div>

        <!-- TAB 2: CREATE / EDIT -->
        <div v-else-if="tab === 'create'" class="modal-body tb-body">
          <ConfigCode kind="source" :value="codeDraft" />
          <div class="row" style="margin-bottom: 6px">
            <div class="lbl"><b>编辑模式</b><span>可视化表单适合快速配置；完整 JSON 模式支持 auth / categories / filters / search 全部能力</span></div>
            <div class="seg">
              <button :class="{ on: !rawJsonMode }" @click="switchToVisualMode">可视化表单</button>
              <button :class="{ on: rawJsonMode }" @click="switchToRawMode">完整 JSON</button>
            </div>
          </div>

          <template v-if="rawJsonMode">
            <textarea v-model="rawJsonText" class="tb-code" style="min-height: 360px; font-family: Consolas, monospace; font-size: 12px" spellcheck="false"></textarea>
            <div class="hint">保存时将执行严格安全校验：在线 endpoint 与 help_url 仅允许 https://，且 headers / auth.inject 严禁覆盖 Host、Content-Length、Transfer-Encoding。</div>
          </template>
          <template v-else>
            <div class="field">
              <label>壁纸源类型</label>
              <div class="seg">
                <button :class="{ on: form.type === 'json_api' }" @click="changeFormType('json_api')">JSON API 接口</button>
                <button :class="{ on: form.type === 'json_feed' }" @click="changeFormType('json_feed')">静态 JSON 订阅</button>
                <button :class="{ on: form.type === 'local_folder' }" @click="changeFormType('local_folder')">本地文件夹源</button>
              </div>
            </div>
            <div class="tb-grid-2">
              <div class="field"><label>壁纸源名称</label><input v-model="form.name" class="text-input" placeholder="如：极简 4K 图库" /></div>
              <div class="field"><label>唯一标识 ID</label><input v-model="form.id" class="text-input" placeholder="字母与连字符" /></div>
            </div>
            <div class="field"><label>简介说明</label><input v-model="form.description" class="text-input" placeholder="展示在壁纸源列表中的一句话介绍" /></div>

            <template v-if="form.type === 'local_folder'">
              <div class="field">
                <label>本地文件夹路径</label>
                <div style="display:flex;gap:8px">
                  <input v-model="form.folder" class="text-input" style="flex:1" placeholder="选择有权使用的现有文件夹" />
                  <button class="btn sm" @click="emit('pick-source-folder')"><FolderOutline class="ico" />浏览</button>
                </div>
              </div>
            </template>
            <template v-else>
              <div class="field">
                <label>HTTPS 接口地址（支持 {page} 与 {q} 占位符）</label>
                <input v-model="form.endpoint" class="text-input" placeholder="https://api.example.invalid/v1/wallpapers?page={page}&q={q}" />
              </div>
              <div class="tb-grid-2">
                <div class="field"><label>列表路径 listPath</label><input v-model="form.listPath" class="text-input" placeholder="data 或 items" /></div>
                <div class="field"><label>总页数路径 pagesPath（可选）</label><input v-model="form.pagesPath" class="text-input" placeholder="meta.last_page" /></div>
              </div>
              <div class="tb-grid-2">
                <div class="field"><label>缩略图字段 map.thumb</label><input v-model="form.map.thumb" class="text-input" placeholder="thumbs.large" /></div>
                <div class="field"><label>原图字段 map.preview</label><input v-model="form.map.preview" class="text-input" placeholder="path" /></div>
              </div>
            </template>
          </template>

          <div class="modal-foot" style="padding: 12px 0 0; border-top: 1px solid var(--line)">
            <button class="btn" @click="tab = 'list'">返回列表</button>
            <div class="grow"></div>
            <button class="btn primary" @click="saveForm">保存壁纸源</button>
          </div>
        </div>

        <!-- TAB 3: SPEC & TEMPLATES -->
        <div v-else class="modal-body tb-body">
          <div class="spec-title">
            <b>ccwall-source/v1 开放壁纸源标准模板</b>
            <ConfigCode kind="source" :value="TEMPLATES[specType]" template-example
              :responses="specType === 'member_api' ? accountResponses : null" />
          </div>
            <div class="seg spec-types" style="flex-wrap:wrap">
              <button :class="{ on: specType === 'json_api' }" @click="specType = 'json_api'">通用 JSON API</button>
              <button :class="{ on: specType === 'member_api' }" @click="specType = 'member_api'">登录与额度</button>
              <button :class="{ on: specType === 'full_spec' }" @click="specType = 'full_spec'">全能力 API</button>
              <button :class="{ on: specType === 'html_list' }" @click="specType = 'html_list'">HTML 网页源</button>
              <button :class="{ on: specType === 'pipe_decrypt' }" @click="specType = 'pipe_decrypt'">管道与解密</button>
              <button :class="{ on: specType === 'rss_feed' }" @click="specType = 'rss_feed'">RSS / Atom</button>
              <button :class="{ on: specType === 'json_feed' }" @click="specType = 'json_feed'">JSON 订阅</button>
              <button :class="{ on: specType === 'local_folder' }" @click="specType = 'local_folder'">本地目录</button>
            </div>
          <div class="spec-note">
            模板默认禁用。替换为获授权的 HTTPS 接口或本地目录，测试通过后再启用。
            <template v-if="specType === 'member_api'">
              <br />用 account.loginRequired 控制是否必须登录。支持设备授权时填写同源 account.device，官网登录可用 HTTPS loginUrl。
              用 account.statusUrl 单独查询，remainingPath、limitPath、memberPath 分别对应剩余次数、总次数和会员状态。
              顶级 downloadPolicy 的 regularDaily 和 memberDaily 分别声明普通用户与会员的每日额度。实际权益以服务端为准。
              在「查看代码」中可切换到「响应示例」。
            </template>
            <template v-else>需要登录或会员额度时，可参考「登录与额度」中的 account 和 downloadPolicy。</template>
          </div>
          <pre class="tb-code spec-code" style="max-height: 350px; overflow: auto; user-select: text">{{ specPretty }}</pre>
          <div class="modal-foot" style="padding: 10px 0 0; border-top: 1px solid var(--line);flex-wrap:wrap">
            <button class="btn sm" @click="copySpec"><CopyOutline class="ico" />复制模板 JSON</button>
            <button class="btn sm primary" @click="exportSpec"><DownloadOutline class="ico" />一键导出 .ccwall-source.json</button>
            <div class="grow"></div>
            <button class="btn sm" @click="startNew(specType)">以此模板新建</button>
          </div>
        </div>
      </div>
    </div>
  </Transition>

  <!-- DPAPI Source Credentials Dialog (paste-only, never username/password!) -->
  <Teleport to="body">
  <Transition name="modal-pop">
    <div v-if="credsDialog.open && credsDialog.source" class="modal-mask" style="z-index: 140" @click.self="closeCredsDialog">
      <div class="modal panel-modal creds-modal">
        <div class="modal-head">
          <div>
            <h2>配置壁纸源凭证 · {{ credsDialog.source.name }}</h2>
            <div class="sub">请前往官网登录后复制凭证并粘贴到下方，本软件不碰账号密码、仅用 Windows DPAPI 加密保存在本机</div>
          </div>
          <button class="modal-close" @click="closeCredsDialog"><CloseOutline class="ico" /></button>
        </div>
        <div class="modal-body" style="display:flex;flex-direction:column;gap:14px">
          <div v-if="credsDialog.reason" class="src-test-banner bad">
            <b>需要更新凭证：</b><span>{{ credsDialog.reason }}</span>
          </div>
          <div class="creds-security-note">
            <ShieldCheckmarkOutline class="ico" />
            <span>凭证独立加密存于本机 source_creds.json，绝不上传、绝不写入日志，导出分享壁纸源文件时也不会携带任何个人凭证。</span>
          </div>
          <div v-for="f in (credsDialog.source.auth?.fields || [])" :key="f.key" class="field">
            <div style="display:flex;align-items:center;justify-content:space-between;gap:8px">
              <label style="margin:0">{{ f.label || f.key }}</label>
              <button v-if="f.help_url" class="btn sm ghost" @click="emit('open-url', f.help_url)">
                <OpenOutline class="ico" />去官网获取凭证
              </button>
            </div>
            <div class="creds-input-wrap">
              <input
                v-model="credsDialog.values[f.key]"
                :type="credsDialog.showPlain[f.key] ? 'text' : 'password'"
                autocomplete="off"
                class="text-input"
                :placeholder="f.placeholder || '粘贴从官网复制的凭证…'"
                @keydown.enter.prevent="submitCreds"
              />
              <button type="button" class="creds-eye-btn" :title="credsDialog.showPlain[f.key] ? '隐藏凭证' : '显示凭证'" @click="credsDialog.showPlain[f.key] = !credsDialog.showPlain[f.key]">
                <EyeOffOutline v-if="credsDialog.showPlain[f.key]" class="ico" />
                <EyeOutline v-else class="ico" />
              </button>
            </div>
          </div>
        </div>
        <div class="modal-foot">
          <button v-if="credsDialog.source.hasAuthSaved" class="btn sm danger" @click="clearCreds(credsDialog.source)">
            <TrashOutline class="ico" />清除已保存凭证
          </button>
          <div class="grow"></div>
          <button class="btn" @click="closeCredsDialog">取消</button>
          <button class="btn primary" @click="submitCreds"><KeyOutline class="ico" />加密保存凭证</button>
        </div>
      </div>
    </div>
  </Transition>
  </Teleport>
</template>

<style scoped>
.source-manage-head,.batch-actions,.bulk-actions{display:flex;align-items:center;flex-wrap:wrap;gap:8px}
.source-manage-head,.bulk-actions{justify-content:space-between}
.bulk-actions{padding:14px 22px;border-bottom:1px solid var(--line);font-size:14px}
.batch-note{flex-basis:100%;font-size:13px;line-height:1.6;color:var(--dim)}
.batch-row{padding:11px 15px;cursor:pointer}
.batch-row.in-review{cursor:default}
.batch-row input{height:18px;width:18px;margin:0;cursor:pointer;accent-color:var(--accent)}
.batch-row b,.batch-row span{overflow-wrap:anywhere}
.batch-row.is-selected:not(.in-review),.batch-row:focus-within{border-color:var(--accent);background:color-mix(in srgb,var(--accent) 9%,var(--panel-2))}
.batch-actions .btn.bulk-remove:not(:disabled){color:white;background:#ba2943;border-color:#ba2943}
.batch-actions .btn.bulk-remove:hover:not(:disabled){background:#9f1832}
.batch-actions button:disabled{opacity:.46;cursor:not-allowed}
.custom-source-card{flex-wrap:wrap;gap:8px}
.custom-source-card .source-meta{flex:1 1 180px;overflow-wrap:anywhere}
.spec-title{display:flex;align-items:center;justify-content:space-between;flex-wrap:wrap;gap:10px;font-size:14px}
.spec-note{color:var(--sub);font-size:12px;line-height:1.7;overflow-wrap:anywhere}
.spec-types{height:auto;align-self:flex-start;max-width:100%;gap:2px}
.spec-types button{flex:none;min-height:29px}
.spec-code{flex:1 0 160px;min-height:160px}
</style>
