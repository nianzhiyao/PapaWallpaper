export function normalize(s) { return String(s || '').toLowerCase() }

export function fitLabel(v) {
  return v === 'contain' ? '适应留边' : v === 'stretch' ? '拉伸铺满' : '裁切铺满'
}

export function fileSizeMb(it) {
  if (!it) return 0
  if (Number.isFinite(Number(it.fileBytes)) && Number(it.fileBytes) > 0) {
    return Number(it.fileBytes) / 1048576
  }
  const raw = String(it.fileMb || '').trim()
  if (!raw) return 0
  const n = parseFloat(raw)
  if (!Number.isFinite(n) || n <= 0) return 0
  const low = raw.toLowerCase()
  if (low.includes('gb')) return n * 1024
  if (low.includes('kb')) return n / 1024
  if (low.endsWith(' b')) return n / 1048576
  return n
}

export function isUnsupportedBrowserVideo(it) {
  if (!it || !it.isVideo) return false
  const p = normalize(it.localPath || it.video || '')
  return p.endsWith('.mkv') || p.endsWith('.avi')
}

export function sizeLabel(v) {
  if (v === null || v === undefined || v === '') return ''
  const raw = String(v).trim()
  const low = raw.toLowerCase()
  const n = parseFloat(raw)
  if (!Number.isFinite(n)) return raw
  if (low.includes('gb')) return `${n.toFixed(2)} GB`
  if (low.includes('kb')) return `${Math.round(n)} KB`
  if (low.endsWith(' b')) return raw
  if (n >= 1024) return `${(n / 1024).toFixed(2)} GB`
  return n >= 10 ? `${n.toFixed(1)} MB` : `${Number(n.toFixed(2))} MB`
}

export function resLabel(it) {
  if (it && it.kind === 'scene') return '互动壁纸'
  if (it && it.rw && it.rh) {
    const w = Number(it.rw)
    const h = Number(it.rh)
    if (w >= 3840) return '4K · ' + w + '×' + h
    return w + '×' + h
  }
  return it && it.isVideo ? '动态视频' : (it && it.provider === 'local' ? '本地壁纸' : '高清壁纸')
}

export function isGibberishName(name) {
  const s = String(name || '').trim().replace(/\.[a-z0-9]{2,5}$/i, '')
  if (!s) return true
  if (/[\u4e00-\u9fa5]/.test(s)) return false
  if (/^_[A-Za-z0-9_-]{8,}$/.test(s)) return true
  if (/^[0-9a-f]{12,}$/i.test(s)) return true
  if (/^[0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12}$/i.test(s)) return true
  if (/^[A-Za-z0-9_-]{14,}$/.test(s) && !/[aeiou]{2}|wall|cat|sky|sea|city|girl|anime|cyber|dark|light|nature|space/i.test(s)) {
    const digits = (s.match(/\d/g) || []).length
    const uppers = (s.match(/[A-Z]/g) || []).length
    if (digits >= 3 || (uppers >= 3 && s.length >= 16)) return true
  }
  return false
}

export function isNoiseWallhavenLabel(s) {
  const t = String(s || '').trim()
  if (!t) return true
  if (/^wallhaven$/i.test(t)) return true
  if (/^general$/i.test(t)) return true
  if (/^wallhaven\s*[·\-–—]/i.test(t)) return true
  if (/^\d{3,5}\s*[x×]\s*\d{3,5}$/i.test(t)) return true
  return false
}

export function friendlyMediaTitle(it, idx = 0) {
  if (!it) return '未命名壁纸'
  const tagPool = [
    ...(Array.isArray(it.tags) ? it.tags : []),
    ...(Array.isArray(it.labels) ? it.labels : [])
  ]
  const cleanTags = []
  for (const t of tagPool) {
    const s = String(t || '').trim()
    if (!s || isNoiseWallhavenLabel(s) || isGibberishName(s)) continue
    if (!cleanTags.includes(s)) cleanTags.push(s)
    if (cleanTags.length >= 2) break
  }
  const raw = String(it.title || it.name || '').trim()
  if (raw && !isGibberishName(raw) && !isNoiseWallhavenLabel(raw)) return raw
  if (cleanTags.length) return cleanTags.join(' · ')
  const n = idx >= 0 ? ` #${idx + 1}` : ''
  if (it.provider === 'local' || it.localPath) {
    return (it.isVideo ? '本地视频' : '本地图片') + n
  }
  if (Number(it.rw) >= 3840) return `4K 精选壁纸${n}`
  return (it.isVideo ? '动态壁纸' : '高清精选壁纸') + n
}

export function isAppVirtualHost() {
  return typeof window !== 'undefined' && window.location && window.location.hostname === 'app.ccwall.local'
}

export function fileUrl(p) {
  if (!p) return ''
  const s = String(p)
  if (/^(https?:|data:|blob:)/i.test(s)) return s
  if (isAppVirtualHost()) {
    return 'https://localfile.ccwall.local/file?p=' + encodeURIComponent(s)
  }
  const norm = s.replace(/\\/g, '/')
  const parts = norm.split('/')
  const enc = parts.map((seg, i) => (i === 0 && /^[A-Za-z]:$/.test(seg) ? seg : encodeURIComponent(seg))).join('/')
  return 'file:///' + enc.replace(/^\/+/, '')
}

export function proxyRemoteImage(it, url) {
  if (!url) return ''
  const s = String(url).trim()
  if (!/^https?:\/\//i.test(s)) return s
  if (/^https:\/\/[a-z0-9-]+\.ccwall\.local\//i.test(s)) return s
  if (!isAppVirtualHost()) return s
  const prov = (it && it.provider) ? String(it.provider) : ''
  if (prov === 'local' || prov === 'scene') return s
  return `https://imgproxy.ccwall.local/?src=${encodeURIComponent(prov)}&url=${encodeURIComponent(s)}`
}

export function thumbSrc(it) {
  if (!it) return ''
  if (it.thumbLocal) return fileUrl(it.thumbLocal)
  if (it.thumb) return proxyRemoteImage(it, it.thumb)
  // Never feed huge raw local images (> 12MB) or videos directly into gallery card <img>
  if (it.localPath && !it.isVideo) {
    const mb = fileSizeMb(it)
    if (mb > 12) return ''
    return fileUrl(it.localPath)
  }
  const fb = (it.isVideo ? '' : it.preview) || ''
  return fb ? proxyRemoteImage(it, fb) : ''
}

export function previewSrc(it) {
  if (!it) return ''
  if (it.localPath && !it.isVideo) return fileUrl(it.localPath)
  if (it.thumbLocal) return fileUrl(it.thumbLocal)
  const u = it.preview || it.thumb || ''
  return u ? proxyRemoteImage(it, u) : ''
}

export function videoSrc(it) {
  if (!it) return ''
  if (it.localPath && it.isVideo) return fileUrl(it.localPath)
  return it.videoPreview || it.video || ''
}
