<script setup>
import { computed, ref } from 'vue'
import ProjectPrompt from '../ProjectPrompt.vue'

const props = defineProps({ request: { type: Object, required: true } })
const emit = defineEmits(['dismiss', 'confirm'])
const scope = ref('cache')
const trash = ref(!!props.request.trash)
const options = computed(() => {
  const r = props.request
  return [
    { id: 'cache', label: '只清理缓存', size: r.cacheSize, count: r.idle,
      text: r.idle ? '清理 ' + r.idle + ' 张闲置缩略图，保留所有壁纸。' : '没有闲置缩略图，所有壁纸都会保留。' },
    { id: 'wallpapers', label: '只清理缓存壁纸', size: r.wallpaperSize, count: r.wallpapers,
      text: '删除 ' + r.wallpapers + ' 张缓存壁纸及对应的本地库记录。' },
    { id: 'all', label: '全部清理', size: r.allSize, count: r.wallpapers + r.idle + r.linked,
      text: '删除 ' + r.wallpapers + ' 张缓存壁纸、对应记录和 ' + (r.idle + r.linked) + ' 张缩略图。' }
  ]
})
const selected = computed(() => options.value.find(o => o.id === scope.value))
</script>

<template>
  <ProjectPrompt title-id="storage-title" label="关闭" @dismiss="emit('dismiss')">
    <div class="storage">
      <template v-if="request.type === 'library_remove'">
        <h2 id="storage-title">移除 {{ request.items.length }} 张壁纸</h2>
        <p class="summary">{{ request.title }}{{ request.items.length > 1 ? ' 等 ' + request.items.length + ' 张' : '' }}</p>
        <label :class="{ chosen: !trash }">
          <input v-model="trash" type="radio" name="remove-mode" :value="false" />
          <span><b>仅从本地库移除</b><small>文件留在原处，桌面保持不变。</small></span>
        </label>
        <label :class="{ chosen: trash }">
          <input v-model="trash" type="radio" name="remove-mode" :value="true" />
          <span><b>移入回收站</b><small>同时移走原文件。无法移入的文件会保留在库中。</small></span>
        </label>
        <p v-if="trash && request.active" class="warn">选中了正在使用的壁纸。继续会先停止所有屏幕的壁纸播放，再移入回收站。</p>
        <p v-else-if="trash" class="warn">收藏和播放列表里引用这些文件的项目可能无法播放。</p>
        <div class="actions">
          <button @click="emit('dismiss')">取消</button>
          <button class="accept" :class="{ destructive: trash }" @click="emit('confirm', { trash })">
            {{ trash ? (request.active ? '停止并移入回收站' : '确认移入回收站') : '确认移除' }}
          </button>
        </div>
      </template>
      <template v-else-if="request.type === 'cache_preview'">
        <h2 id="storage-title">清理壁纸缓存</h2>
        <p class="summary">共 {{ request.wallpapers + request.retained }} 张壁纸，{{ request.thumbs }} 张缩略图<span v-if="request.temporary">，{{ request.temporary }} 个临时文件</span><span v-if="request.active">，其中 {{ request.active }} 张壁纸正在使用</span><span v-if="request.folders > 1">，含以前的缓存位置</span>。</p>
        <p v-if="request.changed" class="warn">文件有变化，已重新统计，请再次确认。</p>
        <label v-for="o in options" :key="o.id" :class="{ chosen: o.id === scope }">
          <input v-model="scope" name="cache-mode" type="radio" :value="o.id" />
          <span><b>{{ o.label }}<em>{{ o.size }}</em></b><small>{{ o.text }}</small></span>
        </label>
        <p class="note">保留导入的原件、另存的文件、桌面使用中、收藏和播放列表引用的壁纸。正在下载的文件也会保留。</p>
        <p v-if="request.offline" class="warn">{{ request.offline }} 个缓存位置不可用，已跳过。</p>
        <p v-if="!selected.count && scope !== 'cache'" class="note">此范围内没有可清理的文件。</p>
        <p v-else-if="scope !== 'cache' && request.wallpapers" class="warn">缓存壁纸会直接删除，不经过回收站。</p>
        <div class="actions">
          <button @click="emit('dismiss')">取消</button>
          <button class="accept" :class="{ destructive: scope !== 'cache' }" :disabled="!selected.count || !request.token"
            @click="emit('confirm', { scope })">清理 {{ selected.size }}</button>
        </div>
      </template>
      <template v-else>
        <h2 id="storage-title">已释放 {{ request.freed }}</h2>
        <div class="counts">
          <b>壁纸</b><span>清理 {{ request.deletedWallpapers }} 张</span><span>保留 {{ request.keptWallpapers }} 张</span>
          <b>缩略图</b><span>清理 {{ request.deletedThumbs }} 张</span><span>保留 {{ request.keptThumbs }} 张</span>
        </div>
        <p v-if="request.active" class="note">保留的壁纸中有 {{ request.active }} 张正在使用。</p>
        <p v-if="request.temporary" class="note">另保留 {{ request.temporary }} 个临时文件。</p>
        <p v-if="request.failed" class="warn">{{ request.failed }} 个文件无法删除，请检查文件占用和权限。</p>
        <p v-if="request.offline" class="warn">跳过 {{ request.offline }} 个不可用的缓存位置。</p>
        <p v-if="request.saved === false" class="warn">本地库写入失败，请在恢复可写后清理失效记录。</p>
        <div class="actions"><button class="accept" @click="emit('dismiss')">完成</button></div>
      </template>
    </div>
  </ProjectPrompt>
</template>

<style scoped>
.storage{padding:25px 26px 22px}
.storage .summary,.storage .note,.storage .warn{margin:10px 0;color:var(--muted);font-size:13px;line-height:1.6}
.storage .summary{margin:8px 0 16px;max-height:65px;overflow:auto}
.storage label{display:flex;gap:11px;border:1px solid var(--edge);border-radius:14px;align-items:center;padding:12px;margin:9px 0;cursor:pointer}
.storage label.chosen{border-color:var(--warm);background:var(--surface)}
.storage input{accent-color:var(--warm);width:16px;height:16px;margin:0;cursor:pointer}
.storage label span{flex:1;min-width:0}
.storage b{display:flex;justify-content:space-between;gap:6px}
.storage em{font-style:normal;font-weight:500;font-size:13px;color:var(--warm)}
.storage small{display:block;color:var(--muted);font-size:12px;line-height:1.55;margin-top:2px}
.storage .warn{color:var(--warm);font-weight:600}
.storage .actions{margin-top:19px;display:flex;justify-content:flex-end;flex-wrap:wrap;gap:10px}
.storage .actions .accept{color:white;background:#95451f;border-color:transparent}
.storage .actions .accept.destructive{background:#b83232}
.storage .actions button:disabled{opacity:.48;cursor:default}
.storage .counts{display:grid;grid-template-columns:auto auto auto;gap:14px 10px;margin-top:18px;padding:16px;border-radius:14px;background:var(--surface)}
</style>
