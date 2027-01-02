import { createApp } from 'vue'
import App from './App.vue'
import './styles.css'
import './skins.css'
import './gallery-layout/layout.css'
import './gallery-layout/layout-v2-main.css'
import './gallery-layout/layout-v2-workspace.css'
import './gallery-layout/adaptive.css'
import { initBridge } from './bridge'

function loadScript(src) {
  return new Promise((res, rej) => {
    const s = document.createElement('script')
    s.src = src
    s.onload = res
    s.onerror = rej
    document.head.appendChild(s)
  })
}

async function boot() {
  if (window.qt && window.qt.webChannelTransport && !window.QWebChannel) {
    try { await loadScript('./qwebchannel.js') } catch (e) { /* 宿主不是 Qt 时忽略 */ }
  }
  try { await initBridge() } catch (e) { console.error('bridge init failed', e) }
  createApp(App).mount('#app')
}

boot()
