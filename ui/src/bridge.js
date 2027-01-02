// 与宿主（C++ / Python）通信的统一封装：QWebChannel 或 WebView2 桥都走这里
let B = null
const subs = new Set()

export function onEvent(fn) {
  subs.add(fn)
  return () => subs.delete(fn)
}

function emit(m) {
  subs.forEach((f) => {
    try { f(m) } catch (e) { console.error(e) }
  })
}

function bind() {
  if (!B) return
  if (B.event && B.event.connect) {
    B.event.connect((raw) => {
      let m
      try { m = typeof raw === 'string' ? JSON.parse(raw) : raw } catch (e) { return }
      emit(m)
    })
  } else if (B.addEventListener) {
    B.addEventListener('event', (e) => {
      const raw = e && e.data !== undefined ? e.data : e
      let m
      try { m = typeof raw === 'string' ? JSON.parse(raw) : raw } catch (err) { return }
      emit(m)
    })
  }
}

export async function initBridge() {
  // 1) Qt WebChannel
  if (window.qt && window.qt.webChannelTransport && window.QWebChannel) {
    await new Promise((res) => {
      new window.QWebChannel(window.qt.webChannelTransport, (ch) => {
        B = ch.objects.bridge
        bind()
        res()
      })
    })
    return B
  }
  // 2) WebView2 宿主注入的 window.ccBridge
  if (window.ccBridge) {
    B = window.ccBridge
    bind()
    return B
  }
  return null
}

const call = (name, ...args) => {
  if (!B || typeof B[name] !== 'function') return Promise.resolve(null)
  try {
    return Promise.resolve(B[name](...args))
  } catch (e) {
    return Promise.reject(e)
  }
}

const json = async (name, ...args) => {
  const r = await call(name, ...args)
  if (typeof r === 'string') {
    try { return JSON.parse(r) } catch (e) { return r }
  }
  return r
}

export const hasBridge = () => !!B

export const api = {
  boot: () => json('api_boot'),
  page: (page, kind, filter, reqId) => call('api_page', page, kind, filter, String(reqId)),
  download: (it) => call('api_download', JSON.stringify(it)),
  downloadFree: (it) => call('api_download_free', JSON.stringify(it)),
  apply: (it) => call('api_apply', JSON.stringify(it)),
  applyLocal: (p, k, t) => call('api_apply_local', p, k, t || ''),
  toggleFav: async (it) => (await call('api_toggle_fav', JSON.stringify(it))) === '1',
  favs: () => json('api_favs'),
  removeFav: (wt) => call('api_remove_fav', String(wt)),
  library: () => json('api_library'),
  removeLibrary: (p) => call('api_remove_library', p),
  ctl: (cmd, val = '') => json('api_ctl', cmd, String(val)),
  engineState: () => json('api_engine_state'),
  saveSettings: (s) => json('api_save_settings', JSON.stringify(s)),
  pickFolder: () => json('api_pick_folder'),
  pickLocal: () => json('api_pick_local'),
  openFolder: (p) => call('api_open_folder', p || ''),
  openUrl: (u) => call('api_open_url', u || ''),
  account: () => json('api_account'),
  quota: () => json('api_quota'),
  qrStart: () => json('api_qr_start'),
  qrPoll: (s) => call('api_qr_poll', s),
  logout: () => json('api_logout'),
  farm: () => call('api_farm'),
  clearCache: () => json('api_clear_cache'),
  win: (cmd) => call('api_window', cmd),
  previewStart: (it) => call('api_preview_start', JSON.stringify(it)),
  previewStop: () => call('api_preview_stop'),
  cardPreview: (slot, wt, url) => call('api_card_preview', Number(slot), String(wt), url),
  cardPreviewStop: (slot) => call('api_card_preview_stop', Number(slot)),
  autostartState: () => json('api_autostart_state'),
  setTheme: (t) => call('api_set_theme', String(t)),
}
