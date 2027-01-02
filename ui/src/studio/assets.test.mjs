import assert from 'node:assert/strict'
import {test} from 'node:test'
import {File} from 'node:buffer'
import {emptyStudio,packStudio,readAssets,readStudio,restoreAssets} from './assets.js'

const png = Buffer.from('iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAQAAAC1HAwCAAAAC0lEQVR42mP8/x8AAwMCAO+/gX8AAAAASUVORK5CYII=', 'base64')
const one = name => new File([png], name)
const page = '<!doctype html><html lang="zh-CN"><head>\n<meta charset="utf-8"><title>测试</title></head><body>雪</body></html>'
test('没有素材时完全保留已有代码',()=>{
  assert.equal(packStudio(page,emptyStudio()),page)
  assert.deepEqual(readStudio(page),{html:page,...emptyStudio()})
})
test('保留开头的字符集，重复打包不嵌套',async()=>{
  const files=await readAssets([one('白雪.png')],[])
  const doc=packStudio(page,{...emptyStudio(),files})
  assert.ok(doc.indexOf('charset')<doc.indexOf('cc-studio-assets'))
  const saved=readStudio(doc)
  assert.equal(saved.html,page)
  assert.deepEqual(saved.files,files)
  assert.equal(packStudio(saved.html,saved),doc)
  assert.throws(()=>packStudio(doc,saved),/重复/)
  assert.throws(()=>readStudio(doc.split('<!--cc-studio-v1:end-->')[0]),/不完整/)
})
test('批量导入失败不影响原素材，重名不区分大小写',async()=>{
  const prev=await readAssets([one('a.png')],[])
  await assert.rejects(readAssets([one('b.png'),one('A.PNG')],prev),/已存在/)
  await assert.rejects(readAssets([one('../a.png')],prev),/文件名/)
  await assert.rejects(readAssets([one('x.js')],prev),/请选择/)
  await assert.rejects(readAssets([{name:'x.png',size:17*1024*1024}],prev),/16 MB/)
  await assert.rejects(readAssets([{name:'x.png',size:16*1024*1024}],[{name:'y.png',size:9*1024*1024}]),/24 MB/)
  await assert.rejects(readAssets(Array.from({length:32},(_,i)=>one(i+'.png')),prev),/32/)
  assert.equal(prev.length,1)
})
test('重开时忽略伪造的类型、模型和越界参数',async()=>{
  const files=await readAssets([one('a.png')],[])
  const project=restoreAssets(page,{files:[{...files[0],mime:'text/html',kind:'glb'}],
    stage:{model:'a.png',clip:8,speed:99,background:'not-a-preset',cues:{0:{name:'a.png',time:1}}}})
  assert.deepEqual(project.files,files)
  assert.deepEqual(project.stage,emptyStudio().stage)
})
