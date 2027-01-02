import validator from './layout-validator.js'

export const STORAGE_KEY='ccwall.galleryLayout.v1'
export const V2_STORAGE_KEY='ccwall.galleryLayout.v2'
// The declaration-only renderer enforces contrast across every actual panel surface.
export function validateGalleryLayout(doc){
  const d=validator.validateLayout(doc),c=d.tokens?.colors
  if(c){
    const surfaces=[c.background,c.backgroundAlt,c.surface,c.surfaceAlt]
    const min=v=>Math.min(...surfaces.map(bg=>validator.contrast(v,bg)))
    if(min(c.text)<4.5||min(c.muted)<3.2||min(c.accent)<3)
      throw new Error('布局实际表面文字、辅助色或强调色对比度不足')
  }
  return d
}
function readVersion(storage,key,version){
  try{
    const raw=storage.getItem(key);if(!raw)return null
    const parsed=validator.parseLayout(raw)
    return parsed.kind==='layout'&&parsed.value.version===version?validateGalleryLayout(parsed.value):null
  }catch{return null}
}
export function loadGalleryLayout(storage){
  return readVersion(storage,V2_STORAGE_KEY,2)||readVersion(storage,STORAGE_KEY,1)
}
export function prepareGalleryLayout(source){
  const parsed=validator.parseLayout(source)
  if(parsed.kind!=='layout')throw new Error('旧 ccwall-theme/v1 请通过原主题工坊导入，不会改变当前布局')
  return validateGalleryLayout(parsed.value)
}
export function persistGalleryLayout(storage,next){
  const checked=next===null?null:validateGalleryLayout(next)
  const previous=new Map([[STORAGE_KEY,storage.getItem(STORAGE_KEY)],[V2_STORAGE_KEY,storage.getItem(V2_STORAGE_KEY)]])
  // The UI changes only after all layout-only persistence operations succeed.
  // Retain a valid v1 fallback while v2 is selected; selecting v1 removes v2.
  try{
    if(checked?.version===2)storage.setItem(V2_STORAGE_KEY,JSON.stringify(checked))
    else if(checked?.version===1){storage.setItem(STORAGE_KEY,JSON.stringify(checked));storage.removeItem(V2_STORAGE_KEY)}
    else{storage.removeItem(V2_STORAGE_KEY);storage.removeItem(STORAGE_KEY)}
  }catch(err){
    for(const [key,value] of previous){
      try{if(value===null)storage.removeItem(key);else storage.setItem(key,value)}catch{}
    }
    throw err
  }
  return checked
}
