const LIMIT = 16 * 1024 * 1024
const compressed = new Set(['KHR_draco_mesh_compression', 'EXT_meshopt_compression',
  'KHR_meshopt_compression', 'KHR_texture_basisu', 'MSFT_texture_dds'])
const nat = n => Number.isSafeInteger(n) && n >= 0
function check(ok, why = 'GLB 数据格式有误') {
  if (!ok) throw new Error(why)
}
function at(items, i) {
  check(nat(i) && i < items.length, '模型引用了不存在的数据')
  return items[i]
}
function list(v = []) {
  check(Array.isArray(v) && v.length <= 65536, '模型列表无效或过长')
  return v
}

// Check image dimensions without decoding pixel buffers in the editor.
function pixels(d, mime) {
  const n = d.byteLength, b = i => d.getUint8(i), u = i => d.getUint16(i)
  if (mime === 'image/png' && n >= 24 && d.getUint32(0) === 0x89504e47)
    return d.getUint32(16) * d.getUint32(20)
  if (mime === 'image/jpeg' && n >= 11 && u(0) === 0xffd8) {
    for (let i = 2; i + 9 < n && b(i) === 255;) {
      const marker = b(++i)
      if (marker === 255) continue
      if (marker === 218 || marker === 217) break
      if (marker >= 192 && marker <= 207 && ![196, 200, 204].includes(marker))
        return u(i + 4) * u(i + 6)
      i += 1 + u(i + 1)
    }
  }
  if (mime === 'image/webp' && n >= 25 && d.getUint32(8) === 0x57454250) {
    const kind = d.getUint32(12)
    if (kind === 0x56503858 && n >= 30)
      return (1+d.getUint16(24,true)+65536*b(26)) * (1+d.getUint16(27,true)+65536*b(29))
    if (kind === 0x5650384c) return (1+(d.getUint32(21,true)&16383)) * (1+((d.getUint32(21,true)>>>14)&16383))
    if (kind === 0x56503820 && n >= 30) return (16383&d.getUint16(26,true)) * (16383&d.getUint16(28,true))
  }
  return 0
}

// Local, single-buffer GLB. Keep the heavy decode in the sandboxed viewer.
export function inspectGlb(buffer) {
  check(buffer instanceof ArrayBuffer && buffer.byteLength >= 28, '请导入完整的 GLB 文件')
  check(buffer.byteLength <= LIMIT, '单个模型不能超过 16 MiB')
  const bytes = new DataView(buffer)
  const u32 = i => bytes.getUint32(i, true)
  check(u32(0) === 0x46546c67 && u32(4) === 2, '仅支持 GLB 2.0 模型')
  check(u32(8) === bytes.byteLength, 'GLB 文件长度不匹配')
  const end = 20 + u32(12)
  check(u32(16) === 0x4e4f534a && end % 4 === 0 && end + 8 <= bytes.byteLength, '缺少完整的 GLB 描述或二进制数据')
  const bin = u32(end)
  check(u32(end + 4) === 0x004e4942 && bin % 4 === 0 && end + 8 + bin === bytes.byteLength, 'GLB 二进制数据不完整')
  let j
  try {
    j = JSON.parse(new TextDecoder('utf-8', { fatal: true }).decode(new Uint8Array(buffer, 20, end - 20)))
  } catch {
    throw new Error('GLB 模型描述无法读取')
  }
  check(j?.asset?.version === '2.0', '仅支持 glTF 2.0 内容')
  const pending = [j]
  while (pending.length) {
    const obj = pending.pop()
    for (const [key, v] of Object.entries(obj)) {
      check(key !== 'uri', '仅支持内嵌二进制素材的 GLB，请移除外链和数据 URI')
      check(!compressed.has(key), '请导出不使用 Draco、Meshopt 或压缩纹理的 GLB')
      if (v && typeof v === 'object' && key !== 'extras') pending.push(v)
    }
  }
  for (const ext of [...list(j.extensionsUsed), ...list(j.extensionsRequired)])
    check(!compressed.has(ext), '请关闭 Draco、Meshopt、KTX2 压缩后重新导出')
  const length = j.buffers?.[0]?.byteLength
  check(list(j.buffers).length === 1 && nat(length) && length > 0 && bin >= length && bin - length < 4, '内嵌缓冲区大小不符')
  const views = list(j.bufferViews), acc = list(j.accessors), images = list(j.images)
  const meshes = list(j.meshes), nodes = list(j.nodes), skins = list(j.skins), animations = list(j.animations)
  const textures = list(j.textures), materials = list(j.materials)
  check(nodes.length <= 4096 && meshes.length <= 2048 && skins.length <= 128 && animations.length <= 256 && images.length <= 64, '模型过于复杂，请精简节点、贴图或动画')
  for (const v of views) {
    const offset = v?.byteOffset ?? 0, step = v?.byteStride
    check(v?.buffer === 0 && nat(offset) && nat(v.byteLength) && v.byteLength > 0 && offset + v.byteLength <= length, '缓冲区范围无效')
    if (step !== undefined) check(nat(step) && step >= 4 && step <= 252 && step % 4 === 0, '缓冲区步长无效')
  }
  let pixelCount = 0
  for (const image of images) {
    const imageView = at(views, image?.bufferView)
    check(['image/png', 'image/jpeg', 'image/webp'].includes(image.mimeType), '内嵌贴图请使用 PNG、JPEG 或 WebP')
    const area = pixels(new DataView(buffer, end + 8 + (imageView.byteOffset ?? 0), imageView.byteLength), image.mimeType)
    check(area > 0, '贴图格式或尺寸无效')
    pixelCount += area
    check(pixelCount <= 32 * 1024 * 1024, '贴图总像素过多，请先缩小贴图')
  }
  for (const tex of textures) at(images, tex?.extensions?.EXT_texture_webp?.source ?? tex?.source)
  const widths = new Map([[5120, 1], [5121, 1], [5122, 2], [5123, 2], [5125, 4], [5126, 4]])
  const dims = new Map([['SCALAR', 1], ['VEC2', 2], ['VEC3', 3], ['VEC4', 4], ['MAT2', 4], ['MAT3', 9], ['MAT4', 16]])
  function range(a, count, w) {
    const v = at(views, a?.bufferView), step = v.byteStride ?? w, offset = a.byteOffset ?? 0
    check(nat(offset) && step >= w && offset + (count - 1) * step + w <= v.byteLength, '顶点或动画数据越界')
  }
  let size = 0
  for (const a of acc) {
    const w = widths.get(a?.componentType) * dims.get(a?.type)
    check(w && nat(a.count) && a.count > 0 && a.count <= 1500000, '顶点或动画数据无效')
    size += w * a.count
    check(size <= 64 * 1024 * 1024, '模型解码后数据过大')
    if (a.bufferView !== undefined) range(a, a.count, w)
    if (a.sparse) {
      const { count, indices, values } = a.sparse
      check(nat(count) && count > 0 && count <= a.count && [5121, 5123, 5125].includes(indices?.componentType), '稀疏数据无效')
      range(indices, count, widths.get(indices.componentType))
      range(values, count, w)
    }
  }
  const faces = meshes.map(mesh => {
    const parts = list(mesh?.primitives)
    check(parts.length, '网格缺少几何数据')
    let total = 0
    for (const p of parts) {
      const pos = at(acc, p?.attributes?.POSITION)
      check(pos.type === 'VEC3', '顶点坐标无效')
      for (const ref of Object.values(p.attributes)) check(at(acc, ref).count === pos.count, '顶点属性数量不符')
      if (p.material !== undefined) at(materials, p.material)
      for (const target of list(p.targets)) {
        check(target && typeof target === 'object')
        for (const i of Object.values(target)) check(at(acc, i).count === pos.count, '形态数据数量不符')
      }
      const idx = p.indices === undefined ? null : at(acc, p.indices)
      if (idx) check(idx.type === 'SCALAR' && [5121, 5123, 5125].includes(idx.componentType), '顶点索引类型无效')
      const n = idx ? idx.count : pos.count, mode = p.mode ?? 4
      check(nat(mode) && mode <= 6 && (mode !== 4 || n % 3 === 0), '网格图元无效')
      total += mode === 4 ? n / 3 : mode >= 5 ? Math.max(0, n - 2) : 0
    }
    return total
  })
  const parents = new Int32Array(nodes.length).fill(-1)
  let triangles = 0, objects = 0
  nodes.forEach((node, id) => {
    check(node && typeof node === 'object')
    if (node.mesh !== undefined) {
      const attrs = node.extensions?.EXT_mesh_gpu_instancing?.attributes
      const copies = attrs ? at(acc, Object.values(attrs)[0]).count : 1
      triangles += at(faces, node.mesh) * copies
      objects++
      check(triangles <= 500000, '模型超过 50 万个三角形，请先减面')
    }
    if (node.skin !== undefined) at(skins, node.skin)
    for (const child of list(node.children)) {
      at(nodes, child)
      check(parents[child] === -1, '模型节点存在多个父级')
      parents[child] = id
    }
  })
  check(objects, '模型中没有可显示的网格')
  for (let i = 0; i < nodes.length; i++) {
    let depth = 0
    for (let k = i; k !== -1; k = parents[k]) check(++depth <= 128, '节点层级过深或存在循环')
  }
  const scenes = list(j.scenes)
  check(list(at(scenes, j.scene ?? 0)?.nodes).length, '模型缺少可显示的场景节点')
  for (const scene of scenes) for (const id of list(scene?.nodes)) {
    at(nodes, id)
    check(parents[id] === -1, '场景根节点无效')
  }
  for (const skin of skins) {
    const joints = list(skin?.joints)
    check(joints.length > 0 && joints.length <= 1024, '骨骼数量无效或过多')
    for (const i of joints) at(nodes, i)
    if (skin.skeleton !== undefined) at(nodes, skin.skeleton)
    if (skin.inverseBindMatrices !== undefined) {
      const bind = at(acc, skin.inverseBindMatrices)
      check(bind.type === 'MAT4' && bind.count >= joints.length, '缺少骨骼绑定数据')
    }
  }
  const clips = animations.map((anim, i) => {
    const channels = list(anim?.channels), samples = list(anim?.samplers)
    check(channels.length && samples.length, '动画缺少关键帧')
    for (const ch of channels) {
      const sampler = at(samples, ch?.sampler)
      at(nodes, ch.target?.node)
      check(sampler && at(acc, sampler.input).type === 'SCALAR', '动画时间轴无效')
      at(acc, sampler.output)
    }
    return typeof anim.name === 'string' && anim.name.trim() ? anim.name : '动作 ' + (i + 1)
  })
  return { nodes: nodes.length, meshes: meshes.length, skins: skins.length, clips, triangles }
}
