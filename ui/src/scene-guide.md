# 爬爬壁纸互动壁纸开放协议
ccwall-scene/v1 · 适用 0.1.14 · Windows / WebView2

## 1. 三分钟跑出第一张壁纸

想从零开始，点「代码工坊 → 新建」。左侧是预览，右侧 index.html 决定画面和交互，scene.json 告诉主程序怎样展示你的作品和设置。改完点「热重载」，不会改变桌面。「保存」加入本地库，「保存并应用」还会切换桌面。

想试现成例子，点本页下方「用独立示例新建作品」。点击画面，星光应移动。保存后到试玩工坊调颜色、半径，关闭呼吸。设为桌面后开启「穿透交互」，点桌面空白处验证。内置壁纸只供使用和调参，示例独立编写。

想改自己的文件，选「导入并编辑」。单文件用 .html 或 .htm。带图片、脚本的作品请选择目录里的 scene.json 或导入 ZIP。软件导入本地副本，修改前保留原工程。冲突时优先另存。已导入的作品从「我的作品」继续编辑。代码工坊只编辑入口 HTML 和清单，srcdoc 预览不能完整解析工程相对路径，多文件作品在试玩和桌面核对。

## 2. 可以直接交给 AI 的任务

请按 ccwall-scene/v1 创建一份原创互动壁纸，主题为【填写主题】，互动为【填写动作和反馈】，右侧可调参数为【填写参数】。返回两个完整文件 scene.json 和 index.html，不要省略代码。用 UTF-8、标准 JSON、相对路径和本地资源。优先单 HTML 内联 CSS 与 JavaScript，不依赖 CDN、密钥、定位或联网天气。仅使用有权分发的资源。桌面用 window.ccwall，试玩用父窗口消息，普通浏览器用原生事件。不得重复响应一次点击。处理尺寸、暂停、恢复、静音、音量、目标帧率。限制粒子数量和寿命。列出测试步骤和未验证项。按下方字段与示例实现。

## 3. 交付结构和字段

推荐 ZIP 根目录直接放 scene.json、index.html 和可选 thumb.jpg、assets/。本地用 ./assets/leaf.png。不要写开发机绝对路径。封面优先 thumb.jpg，其次 thumb.png、thumb.svg。建议 16:9。

- schema 固定为 ccwall-scene/v1。id 是持久标识，建议用小写英文、数字和连字符，例如 my-sky-01。不要使用内置作品 ID。同作品升级保持 id，另存副本换 id。编辑器顶部的名称和目录 ID 保存时优先。
- name 为展示名。author、description、version、tags 分别为作者、简介、作品版本和字符串标签数组。作品版本独立于软件版本。
- entry 推荐 index.html。允许相对 .html 或 .htm 路径，最多 128 字符，禁止绝对路径、冒号、反斜杠或连续两个点。
- features 为能力标签数组。pointer 表示交互，time 表示时间，weather 表示天气效果，audio 表示作品发声；audioSpectrum 表示可申请系统播放匿名频谱，hardware 表示可申请硬件读取。写标签不会自动实现功能或权限。
- properties 是数组。每项有唯一 key、面向用户的 label、type、同类型 default。group 可选，按第一次出现顺序分组，未填归入常规。
  range 或 slider 使用数字 min、max、step。toggle 或 bool 使用布尔值。color 用 #RRGGBB。text 或 string 用字符串。select 的 options 可写 ["slow","fast"] 或 [{"label":"慢","value":"slow"},{"label":"快","value":"fast"}]，default 应为 value。
- 例子中的 radius 从清单传到 props.radius，再参与绘制。只写清单而不读取 props 不会改变画面。宿主保存声明的参数，运行时的动画进度需作者自行管理。

## 4. 同一份代码适配三处

桌面   有 window.ccwall?.__v1 时注册以下回调。注册时可能立即收到已有状态，先初始化变量。没有 SDK 时也要能启动。
- onPointer(fn) 接收 event 为 down、move、up、click。nx、ny 在 0 到 1 之间，乘视口宽高得到 CSS 坐标。用 down 或 click 其中一个做单击。坐标换算需考虑居中裁切、缩放和黑边。
- onProps(fn) 收到参数对象，例如 {radius:40}。合并默认值并校验范围。
- onState(fn) 收到 paused、muted、volume 和 targetFps。音量 0 到 100，静音优先。最终增益建议用 muted 或 paused 时为 0，否则 volume/100 乘作品自身音量。声音可能需首次交互解锁。试玩音量与桌面主音量独立。
- onEnv(fn) 接收 time 和可选 weather。time 可含 hour、minute、hourFloat、timeText、dateText。缺失时用 new Date()。天气可能为空或手动模拟，kind 可为 clear、cloudy、fog、rain、storm、snow，其他字段按需读取。不要假定提供实时城市天气。
- getState() 返回 props、env、state 快照。每次真正绘制结束后可调用 window.ccwall?.__reportFrame?.()，暂停不报帧。

试玩与代码预览   监听 message，确认 e.source === parent 且 e.data.__ccwallScene 为真。type 为 props 时读 m.props，state 读 m.paused 等顶层字段，env 读 m.time、m.weather。点击用原生 pointerdown。代码预览使用清单默认值，试玩右栏发实时值。请勿依赖主程序内部命令。

普通浏览器   没有宿主时使用本地默认值、Date 和 DOM 事件。不要假定 iframe 可用 localStorage，失败时保留内存值。

## 5. 性能与验收

1. 先在 1366×768、2560×1440 和宽屏上检查边界，点击四角不偏移。画布逻辑尺寸和设备像素分开计算。
2. 默认 30 帧，尊重 targetFps。动画按时间差推进，避免 60 帧时速度翻倍。只维护一条绘制循环。paused 或页面隐藏时停止绘制和声音，恢复时重置时间基准。
3. 连点 100 次，确认对象数有上限且过期回收。暂停恢复 5 次，确认没有新增重复监听器和绘制循环。
4. 调参后重新打开，确认持久化。预览能响而桌面没声音，检查桌面底栏静音、音量、应用规则和作品自身开关。
5. 黑屏先看脚本报错、entry 和大小写。预览有效但桌面点不动，确认穿透交互、暂停状态、窗口遮挡和 onPointer。浏览器能动但试玩不响应设置，确认消息监听和 key。

## 6. 完整可运行示例

### scene.json
~~~
{
  "schema": "ccwall-scene/v1",
  "id": "star-follow-demo",
  "name": "星光随行",
  "version": "1.0.0",
  "author": "开放协议示例",
  "description": "点击移动星光，调节颜色与大小。",
  "entry": "index.html",
  "features": [
    "pointer"
  ],
  "tags": [
    "示例"
  ],
  "properties": [
    {
      "group": "光效",
      "key": "tint",
      "label": "星光颜色",
      "type": "color",
      "default": "#ffde99"
    },
    {
      "group": "光效",
      "key": "radius",
      "label": "半径",
      "type": "range",
      "min": 10,
      "max": 96,
      "step": 1,
      "default": 40
    },
    {
      "group": "动态",
      "key": "pulse",
      "label": "呼吸",
      "type": "toggle",
      "default": true
    }
  ],
  "community": {
    "schemaVersion": 1,
    "authorId": "",
    "workId": "",
    "releaseId": "",
    "licenses": {
      "code": "",
      "assets": ""
    },
    "derivedFrom": "",
    "requires": [],
    "permissions": [],
    "assets": []
  }
}
~~~

### index.html
~~~
<!doctype html>
<html lang="zh-CN">
<head>
<meta charset="utf-8">
<title>星光随行</title>
<style>
body{margin:0;overflow:hidden;background:radial-gradient(ellipse at 65% 85%,#284462,#101934 63%,#080e21)}
canvas{display:block;width:100vw;height:100vh;touch-action:none}
</style>
</head>
<body>
<canvas aria-label="点击移动星光"></canvas>
<script>
const canvas=document.querySelector('canvas'), g=canvas.getContext('2d')
const api=window.ccwall
const opts={tint:'#ffde99',radius:40,pulse:true}
let x=.5,y=.5,frame=0,last=-1000,paused=false,fps=30
function draw(t){
  const w=innerWidth,h=innerHeight
  g.clearRect(0,0,w,h)
  for(let i=1;i<=85;i++){
    g.fillStyle='rgba(223,237,255,'+(.16+(i%6)*.09)+')'
    g.fillRect(w*(i*.61803%1),h*(i*i*.331%1),1+i%2,1+i%2)
  }
  const r=Math.max(10,Math.min(96,Number(opts.radius)||40))*(opts.pulse?1+.09*Math.sin(t*.002):1)
  const c=/^#[0-9a-f]{6}$/i.test(opts.tint)?opts.tint:'#ffde99'
  const glow=g.createRadialGradient(x*w,y*h,0,x*w,y*h,r*3)
  glow.addColorStop(0,'#fffceb');glow.addColorStop(.08,c);glow.addColorStop(.34,c+'50');glow.addColorStop(1,c+'00')
  g.fillStyle=glow;g.fillRect(x*w-r*3,y*h-r*3,6*r,6*r)
  api?.__reportFrame?.()
}
function loop(t){
  frame=0
  if(paused||document.hidden)return
  if(t-last>=1000/fps-.8){draw(t);last=t}
  if(opts.pulse)frame=requestAnimationFrame(loop)
}
function refresh(){
  cancelAnimationFrame(frame);last=-1000
  if(!paused&&!document.hidden)frame=requestAnimationFrame(loop)
}
function resize(){
  const d=Math.min(devicePixelRatio,2)
  canvas.width=innerWidth*d;canvas.height=innerHeight*d;g.setTransform(d,0,0,d,0,0)
  refresh()
}
function move(a,b){if(!paused&&Number.isFinite(a)&&Number.isFinite(b)){x=a;y=b;refresh()}}
function settings(p){Object.assign(opts,p);refresh()}
function state(s){paused=!!s.paused;fps=Math.min(60,Math.max(1,Number(s.targetFps)||30));refresh()}
if(api?.__v1){
  api.onPointer(e=>{if(e.event==='down')move(e.nx,e.ny)})
  api.onProps(settings);api.onState(state)
}else{
  canvas.onpointerdown=e=>move(e.clientX/innerWidth,e.clientY/innerHeight)
  addEventListener('message',e=>{
    const m=e.data
    if(e.source!==parent||!m?.__ccwallScene)return
    if(m.type==='props')settings(m.props)
    if(m.type==='state')state(m)
  })
}
addEventListener('resize',resize)
document.addEventListener('visibilitychange',refresh)
resize()
</script>
</body>
</html>
~~~

## 7. 进阶联动控件（可选）
需要数量联动或动作按钮的 HTML 场景可在预览中使用下面的动态协议。它替代静态控件的显示，仍通过已声明的属性保存值。仅传数据，不传 HTML、脚本或任意 DOM。第三方已有的任意网页表单不会自动被扫描。

```js
let light = 70
function renderPanel() {
  parent.postMessage({ccwallControls:1,pages:[{title:'光景',rows:[
    {label:'明暗',items:[{id:'light',type:'range',min:0,max:100,step:1,value:light,unit:'%'}]}
  ]}]}, '*')
}
if (window !== parent) addEventListener('message', e => {
  const m = e.data
  if (e.source !== parent || !m?.__ccwallScene) return
  if (m.type === 'controlsRequest') renderPanel()
  if (m.type === 'props') {light = Number(m.props.light ?? 70); renderPanel()}
  if (m.type === 'controlsReset') {light = 70; renderPanel()}
  if (m.type === 'control' && m.id === 'light') {
    light = Number(m.value)
    parent.postMessage({ccwallValue:1,key:'light',value:light}, '*')
    renderPanel()
  }
})
window.ccwall?.onProps(p => { light = Number(p.light ?? 70) })
```

在场景绘制逻辑中读取 light。动态控件支持 button（label、active、可选 swatch）、color、range（commit 为 false 时仍在拖动）、select（options 为值和文案组成的二元数组列表）。每页最多 40 行，每行最多 16 项，最多 8 页。桌面右上角的快捷设置目前由内置锦鲤池实现。


## 可选的作品信息 community

旧场景无须填写。schemaVersion 固定为 1。authorId、workId、releaseId 分别表示作者、作品和发布版本的标识，未分配时留空。derivedFrom 可填写原作标识。licenses.code 与 licenses.assets 分别填写代码与素材的实际授权，留空表示尚未声明。

requires、permissions、assets 是为依赖、权限和资源清单预留的数组，当前请留空。填写字段不会开启权限、联网、上传作品或改变原有授权。硬件或系统播放频谱读取仅通过相应 features 声明及用户本次明确授权。不要填入凭证、本机路径或私人存档。


## 7. 硬件监控（自 0.1.13 起，可选能力）

仅在 scene.json 的 features 数组中明确加入 "hardware" 才有资格申请。默认关闭；请到工坊由用户明确点击授权。试玩授权只属于当前加载的文档；已保存 URL 必须完成该文档的独立安全桥接，导航/编辑、切换、热重载、离开或隐藏窗口会撤回，任何后续同源页面也不会继承。桌面须先把同一作品应用到指定实际屏幕，再单独授权。作品不能自己申请、扩大或保存权限。

桌面 SDK：window.ccwall.onHardware(fn)；试玩及代码预览：可监听父窗口 message（e.source === parent 且 e.data.__ccwallScene === true、type === "hardware"）。参数含 scope、status、monitor、targetFps（目标上限）、drawFps（实际绘制，可能为空）以及 metrics。只有 status === "active" 且 metrics 非 null 才读取指标；其他状态立即清空 UI，禁止把上次数字当成当前数据。

metrics 字段：cpuPercent、gpuPercent、cpuTemperatureC、gpuTemperatureC、thermalZoneC、memoryUsedMiB、memoryTotalMiB、processTreePrivateMiB、processTreeWorkingSetMiB、processTreePartial、gpuPartial、available、gpuMethod（busiest-physical-engine）、thermalZoneMethod（ACPI-thermal-zone 或 unavailable）、sampleAgeMs。本机采样约 1 Hz；每项可能为 null；温度不支持显示不可用，gpuPartial/processTreePartial 为真时标明部分可读/统计。单位为百分比、摄氏度、MiB、毫秒。

每次真正完成画面绘制后可调用 window.ccwall?.__reportFrame?.()；不得报告无绘制的 rAF。试玩无报帧时 drawFps 为空，桌面实测由宿主提供，二者都不是目标 FPS。 自0.1.14，保存URL作品若不自带SDK，可在每次真实完成绘制后调用 `window.__ccwallPreviewReportFrame?.()`，仅当前文档端口且已授权时有效；旧裸 postMessage 回退不接受，未报帧继续显示未知。离线独立示例见「新建硬件观察示例（默认关闭）」。无需联网、无需读取本地其他文件，也不要上传用户指标。


## 音频律动（自 0.1.14 起，可选能力）

`features: ["audioSpectrum"]` 仅申请本机系统正在播放声音的匿名频谱；原有 `audio` 仍只表示作品发声，不能据此采集频谱。默认关闭，仅用户在可信工坊明确点击授权才开始。试玩与桌面、硬件读取各自独立；桌面须已应用同一作品，明确选择真实显示器。编辑、热重载、切换作品或离开/隐藏试玩窗口立即撤回试玩权限。普通已保存 URL 作品必须与宿主完成当前文档的独立安全桥接；导航即失效，不向后续同源页面转发旧授权。桥接未完成时，请从作品库重新打开或在代码工坊热重载试玩。单一作品暂停或撤回即停止向该作品发送数据；所有有效订阅停止时才关闭宿主统一采样。设备变化、采集失败需用户重新授权，不自动重试。宿主不上传或保存原音/频谱；第三方作品脚本仍可能具有其原有网络能力，只向信任的作品授权。不得请求录音、歌曲名、文件、原始波形，不改变系统音量或上传本机数据。

桌面 SDK: `ccwall.onAudioSpectrum(fn)`；`ccwall.getState().audioSpectrum` 为最新独立状态快照。声明能力的代码工坊预览支持同一 SDK；保存 URL 作品使用当前文档桥接的父窗口消息，校验 `e.source === parent && e.data?.__ccwallScene === true && e.data.type === "audioSpectrum"`。URL 作品应另外校验宿主来源 `https://app.ccwall.local`。只有 status 为 active 且 spectrum 非 null 时读取。其他状态（starting/paused/revoked/unavailable）或断开立即清空视觉，静态等待，不沿用旧值。

匿名谱格式：`{type:"audioSpectrum",scope:"preview"|"desktop",status,monitor,spectrum:null|{bins:[128 个数],low,mid,high,rms}}`。数值为归一化 0..1，bins 从低到高。无声时可为零，不代表设备不可用；失败时为 null。宿主对同一文档的 `__audioSequence` 单调排序，等序撤回/暂停仅可清除，不得恢复 active。不要将频谱保存、上传或推断媒体身份。无需音源文件或外部服务。可在「开放协议」新建“新建音频律动示例（默认关闭）”，它自身不播放任何声音。
