import { modelBundle } from './modelBundle.js'
import { defineConfig } from 'vite'
import vue from '@vitejs/plugin-vue'

export default defineConfig({
  base: './',
  plugins: [vue(), modelBundle()],
  build: {
    outDir: 'dist',
    emptyOutDir: true,
    target: 'chrome110',
    cssCodeSplit: true,
    assetsInlineLimit: 8192,
    chunkSizeWarningLimit: 2000,
  },
})
