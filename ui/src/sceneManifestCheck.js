// UI-only pre-save checks for authored code drafts. Not a native import security boundary.
const own=(o,k)=>Object.prototype.hasOwnProperty.call(o,k)
const object=x=>x!==null&&typeof x==='object'&&!Array.isArray(x)
const finite=x=>typeof x==='number'&&Number.isFinite(x)
const scalar=x=>(typeof x==='string'&&x.length>0)||finite(x)||typeof x==='boolean'
export function validateCodeSceneManifest(m) {
  if(!object(m))return 'scene.json 必须是 JSON 对象'
  if(m.schema!=='ccwall-scene/v1')return 'schema 必须是 ccwall-scene/v1'
  if(typeof m.id!=='string'||!/^[a-z0-9](?:[a-z0-9_-]{0,46}[a-z0-9])?$/.test(m.id))
    return '目录 ID 需 1–48 位小写英数，可包含中间的 - 或 _，避免规范化后覆盖同名作品'
  if(typeof m.name!=='string'||!m.name.trim())return '请填写作品名称'
  const entry=m.entry
  if(typeof entry!=='string'||!entry||new TextEncoder().encode(entry).length>128||
    entry.startsWith('/')||entry.includes('\\')||entry.includes(':')||entry.includes('..')||!/\.(html|htm)$/i.test(entry))
    return 'entry 必须为安全相对 HTML 路径（建议 index.html）'
  if(m.features!==undefined&&(!Array.isArray(m.features)||m.features.some(x=>typeof x!=='string'||!x.trim())))return 'features 必须为字符串标签数组'
  if(m.tags!==undefined&&(!Array.isArray(m.tags)||m.tags.some(x=>typeof x!=='string')))return 'tags 必须为字符串数组'
  if(!Array.isArray(m.properties))return 'properties 必须为数组'
  const seen=new Set()
  for(let i=0;i<m.properties.length;i++){
    const p=m.properties[i],prefix='properties['+(i+1)+']：'
    if(!object(p)||typeof p.key!=='string'||!p.key.trim()||['__proto__','prototype','constructor'].includes(p.key))
      return prefix+'缺少合法 key'
    if(seen.has(p.key))return prefix+'key 重复：'+p.key
    seen.add(p.key)
    if(typeof p.label!=='string'||!p.label.trim())return prefix+'缺少 label'
    if(!own(p,'default'))return prefix+'缺少 default'
    if(['range','slider'].includes(p.type)){
      const min=p.min??0,max=p.max??100,step=p.step??1
      if(![min,max,step,p.default].every(finite)||min>=max||step<=0||p.default<min||p.default>max)
        return prefix+'数字 min/max/step/default 无效或越界'
    }else if(['toggle','bool'].includes(p.type)){
      if(typeof p.default!=='boolean')return prefix+'布尔默认值必须 true 或 false'
    }else if(p.type==='color'){
      if(typeof p.default!=='string'||!/^#[0-9a-f]{6}$/i.test(p.default))return prefix+'颜色使用 #RRGGBB'
    }else if(['text','string'].includes(p.type)){
      if(typeof p.default!=='string')return prefix+'文本默认值必须是字符串'
    }else if(p.type==='select'){
      if(!Array.isArray(p.options)||!p.options.length)return prefix+'select 缺少选项'
      const values=[]
      for(const x of p.options){
        if(scalar(x)) values.push(x)
        else if(object(x)&&typeof x.label==='string'&&x.label.trim()&&scalar(x.value)) values.push(x.value)
        else return prefix+'选项使用标量或 {label,value} 对象'
      }
      if(new Set(values).size!==values.length||!values.includes(p.default))return prefix+'选项 value 重复或 default 未匹配'
    }else return prefix+'当前工坊不支持该参数类型'
  }
  return ''
}

