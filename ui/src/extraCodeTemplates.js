import rippleHtml from './starter-ripple/index.html?raw'
import rippleManifest from './starter-ripple/scene.json?raw'
import horizonHtml from './starter-horizon/index.html?raw'
import horizonManifest from './starter-horizon/scene.json?raw'
const templates={
  'ripple-weave':{html:rippleHtml,manifest:rippleManifest},
  'dawn-horizon':{html:horizonHtml,manifest:horizonManifest}
}
// Additional templates only; star, hardware and future audio entries stay in their existing routes.
export function extraCodeTemplate(key){
  const item=Object.prototype.hasOwnProperty.call(templates,key)?templates[key]:null
  return item?{html:item.html,manifest:JSON.parse(item.manifest)}:null
}

