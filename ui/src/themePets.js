import { shafa } from './shafa.js'

// Keys are persisted by the native app and by imported themes. Only the display names change.
const art = import.meta.glob('./assets/huaya/*.png', { eager: true, import: 'default', query: '?url' })
const cards = import.meta.glob('./assets/huaya-cards/*.png', { eager: true, import: 'default', query: '?url' })

function companion(id, name, bio, greeting, extra) {
  return {
    id, name, bio, greeting, extra, uploadKey: 'huaya_pick_' + id,
    src: art['./assets/huaya/' + id + '.png'],
    thumb: cards['./assets/huaya-cards/pet-' + id + '.png']
  }
}

export const SKINS = [
  { key: 'obsidian', name: '午夜影院', tag: '曜石黑 · 静谧银灰', accent: '#8f96a3', second: '#c3c9d2',
    pet: companion('01', '墨幕', '一只爱看老电影的小猫', '嘘，给你留了中间的座位。', '散场啦，送你一张星星票根！') },
  { key: 'pop3d', name: '蜜桃汽水', tag: '蜜桃粉 · 立体糖果', accent: '#ff5c4d', second: '#ffb800',
    pet: companion('02', '跳糖', '一只追着泡泡跑的小狗', '啵！鼻尖上有个桃子味的泡泡。', '一二三，泡泡全飞起来啦！') },
  { key: 'cyber', name: '霓虹夜巡', tag: '霓虹青 · 未来科技', accent: '#00e5ff', second: '#ff7a00', lightAccent: '#0284c7', lightSecond: '#ea580c',
    pet: companion('03', '小巡', '一只负责夜间巡逻的小狗', '今晚的路灯，我都点亮了。', '巡逻完毕，发现一位老朋友！') },
  { key: 'kabutack', name: '赤焰骑士', tag: '烈焰红 · 银色机甲', accent: '#e11d48', second: '#facc15', lightAccent: '#dc2626', lightSecond: '#f59e0b',
    pet: companion('04', '赤铆', '一只穿着小铠甲的猫咪', '我的盾牌，也能给你挡雨。', '骑士报到！伸爪，击掌！') },
  { key: 'orange', name: '橘园晴日', tag: '鲜橙色 · 阳光果园', accent: '#f97316', second: '#22c55e', lightAccent: '#ea580c',
    pet: companion('05', '柑仔', '一只在橘子园长大的小猫', '这一瓣最甜，给你。', '咦，头顶又长出一片叶子！') },
  { key: 'aurora', name: '极光琉璃', tag: '梦幻紫 · 通透琉璃', accent: '#8b5cf6', second: '#06b6d4',
    pet: companion('06', '流萤', '一只收集彩色微光的小猫', '看，尾巴尖上还有一点晚霞。', '闭上眼，许一个愿吧。') },
  { key: 'stitch', name: '星河绒毯', tag: '星云蓝 · 柔软毛绒', accent: '#2563eb', second: '#38bdf8',
    pet: companion('07', '星绒', '一只喜欢数星星的小狗', '毯子分你一半，一起看星星。', '数着数着，星星跑到耳朵上啦！') },
  { key: 'doraemon', name: '晴空邮局', tag: '天空蓝 · 暖心来信', accent: '#009fe8', second: '#ef4444',
    pet: companion('08', '兜兜', '一只挎着邮包的小狗', '有你的信，寄件人是今天的晴空。', '加急送达，一个大大的拥抱！') },
  { key: 'pleasant', name: '初雪风铃', tag: '冰雪蓝 · 纯白铃音', accent: '#0ea5e9', second: '#facc15',
    pet: companion('09', '铃雪', '一只爱在雪里撒欢的小狗', '叮铃，第一片雪落下来啦。', '雪地里的小脚印，都是我踩的。') },
  { key: 'lazy', name: '奶油午后', tag: '布丁黄 · 慵懒时光', accent: '#f59e0b', second: '#fb7185',
    pet: companion('10', '酪酪', '一只喜欢晒太阳的小猫', '再陪我眯五分钟嘛～', '翻个身，换一边晒太阳。') },
  shafa
]

// The limited companion only belongs to the pre-existing optional theme.
// Never add it to the built-in choices or rename another theme using its base.
const flight = {
  name: '云端飞行', tag: '玫瑰粉 · 飞行梦想',
  pet: companion('11', '铆豆', '一只戴着风镜的小狗', '坐稳啦，我们去云朵上兜风！', '绕过那朵云，就到家啦！')
}
export function petForTheme(skin, customTheme) {
  if (customTheme) return customTheme.id === 'kabutack-q' ? flight.pet : null
  return SKINS.find(s => s.key === skin)?.pet || null
}

export function customLabel(theme) {
  const title = typeof theme.name === 'string' ? theme.name.trim() : ''
  const standard = theme.id === 'kabutack-q' && (!title || /^铁甲小宝[\s·・-]*Q\s*版(?:限定)?$/i.test(title) || title === flight.name)
  return standard ? { name: flight.name, tag: flight.tag } : { name: theme.name || theme.id, tag: theme.tag || '自定义主题' }
}

