import assert from 'node:assert/strict'
import { readFileSync } from 'node:fs'
import { test } from 'node:test'
import { inspectGlb } from './glb.js'

function model(edit = () => {}) {
  const j = {
    asset: { version: '2.0' }, scenes: [{ nodes: [0] }], nodes: [{ mesh: 0 }],
    buffers: [{ byteLength: 36 }], bufferViews: [{ buffer: 0, byteLength: 36 }],
    accessors: [{ bufferView: 0, componentType: 5126, type: 'VEC3', count: 3, min: [0, 0, 0], max: [1, 1, 0] }],
    meshes: [{ primitives: [{ attributes: { POSITION: 0 } }] }],
  }
  edit(j)
  const json = Buffer.from(JSON.stringify(j))
  const size = (json.length + 3) & ~3
  const data = Buffer.alloc(size + 28 + 36)
  data.write('glTF')
  data.writeUInt32LE(2, 4)
  data.writeUInt32LE(data.length, 8)
  data.writeUInt32LE(size, 12)
  data.write('JSON', 16)
  data.fill(32, 20, 20 + size)
  json.copy(data, 20)
  data.writeUInt32LE(36, 20 + size)
  data.write('BIN', 24 + size)
  data.writeFloatLE(1, 28 + size + 12)
  data.writeFloatLE(1, 28 + size + 28)
  return data.buffer
}
test('静态模型', () => {
  assert.deepEqual(inspectGlb(model()), { nodes: 1, meshes: 1, skins: 0, clips: [], triangles: 1 })
})
test('拒绝不完整及过大的模型', () => {
  assert.throws(() => inspectGlb(model().slice(0, -4)), /长度/)
  assert.throws(() => inspectGlb(new ArrayBuffer(16*1024*1024+1)), /16 MiB/)
})
for (const [why, fn, message] of [
  ['外部图片', j => { j.images = [{uri: 'local.png'}] }, /外链/],
  ['内嵌 URI', j => { j.buffers[0].uri = 'data:application/octet-stream;base64,AAAA' }, /URI/],
  ['压缩纹理', j => { j.extensionsUsed = ['KHR_texture_basisu'] }, /KTX2/],
  ['压缩网格', j => { j.meshes[0].primitives[0].extensions = {KHR_draco_mesh_compression:{}} }, /Draco/],
  ['节点层级', j => { j.nodes[0].children = [0] }, /层级/],
  ['节点引用', j => { j.nodes[0].children = [5] }, /不存在/],
  ['缓冲视图', j => { j.bufferViews[0].byteLength = 40 }, /缓冲区/],
  ['顶点范围', j => { j.accessors[0].count = 6 }, /越界/],
  ['骨骼引用', j => { j.skins = [{ joints:[1] }] }, /不存在/],
  ['动画引用', j => { j.animations = [{channels:[{sampler:1}], samplers:[{}]}] }, /不存在/],
]) test('检查' + why, () => assert.throws(() => inspectGlb(model(fn)), message))
if (process.argv[2]) test('白猫骨骼和动作', () => {
  const glb = inspectGlb(Uint8Array.from(readFileSync(process.argv[2])).buffer)
  assert.ok(glb.skins && glb.triangles > 0)
  assert.ok(glb.clips.length >= 2)
  console.log(glb)
})
test('识别内嵌贴图及累计像素预算', () => {
  const data = model(j => {
    j.images = [{bufferView:0, mimeType:'image/png'}]
    j.textures = [{source:0}]
  })
  const header = new DataView(data, data.byteLength - 36)
  header.setUint32(0, 0x89504e47)
  header.setUint32(16, 512)
  header.setUint32(20, 512)
  assert.equal(inspectGlb(data).meshes, 1)
  header.setUint32(16, 8192)
  header.setUint32(20, 8192)
  assert.throws(() => inspectGlb(data), /像素/)
})
