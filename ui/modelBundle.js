// The main app only loads this virtual text chunk for a 3D project.
// The compiled wallpaper embeds it and the license, with no network dependency.
import { build } from 'vite'
import { fileURLToPath } from 'node:url'
import { readFileSync } from 'node:fs'

export function modelBundle(){
  const id = 'virtual:cc-model-player'
  const entry = fileURLToPath(new URL('./src/studio/modelPlayer.js',import.meta.url))
  return {
    name:'cc-offline-model',
    resolveId(v){if(v===id)return '\0'+id},
    async load(v){
      if(v!=='\0'+id)return
      this.addWatchFile(entry)
      const result=await build({ configFile:false, publicDir:false, logLevel:'error',
        build:{write:false, target:'chrome110', lib:{entry,formats:['iife'],name:'CcStudioModel'}} })
      const text=result[0].output.find(c=>c.type==='chunk').code
      const license=readFileSync(new URL('./node_modules/three/LICENSE',import.meta.url),'utf8')
      return 'export default '+JSON.stringify('/* Three.js\n'+license+'\n*/\n'+text)
    }
  }
}
