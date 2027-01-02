import kitten from './assets/shafa/kitten.jpg'

// Built in separately from any imported custom:shafa-at-home copy.
const palette = {
  "baseSkin": "obsidian",
  "layout": "island",
  "radius": {
    "card": 18,
    "panel": 22,
    "button": 13
  },
  "surface": {
    "blur": 12,
    "opacity": 94,
    "borderWidth": 1,
    "borderStyle": "solid",
    "shadow": "soft"
  },
  "font": {
    "preset": "system",
    "scale": 100
  },
  "cardHover": "lift",
  "light": {
    "bg": "#fff4db",
    "bg2": "#ffdf9c",
    "panel": "#fffefa",
    "panel2": "#fff7eb",
    "panel3": "#ffe7c1",
    "text": "#46291a",
    "sub": "#705139",
    "dim": "#806046",
    "accent": "#a44111",
    "accent2": "#965a0b",
    "line": "rgba(105,72,50,.16)",
    "btnBg": "linear-gradient(125deg,#c1530a,#a63c0a)",
    "btnFg": "#fffefa"
  },
  "dark": {
    "bg": "#39261c",
    "bg2": "#231912",
    "panel": "#2d201a",
    "panel2": "#392c21",
    "panel3": "#503929",
    "text": "#fff3dc",
    "sub": "#f1dcc6",
    "dim": "#d5bfa7",
    "accent": "#ffb476",
    "accent2": "#ffda78",
    "line": "rgba(249,210,172,.17)",
    "btnBg": "linear-gradient(125deg,#ffcf93,#ffab70)",
    "btnFg": "#3a231a"
  },
  "bg": {
    "mode": "gradient",
    "angle": 125
  }
}

export const shafa = {
  key: 'shafa', name: '沙发在家', tag: '奶白 · 橘色 · 蜜糖黄', palette,
  accent: palette.dark.accent, second: palette.dark.accent2,
  lightAccent: palette.light.accent, lightSecond: palette.light.accent2,
  pet: {
    id: 'shafa', name: '沙发', bio: '粉鼻子旁有一小点橘色',
    greeting: '椅子给你留了一半。', extra: '喵，往这边坐一点。',
    uploadKey: 'shafa_pick', src: kitten, thumb: kitten
  }
}
