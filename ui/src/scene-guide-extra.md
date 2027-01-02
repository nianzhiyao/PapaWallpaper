## 扩展模板（纯代码，无声、无权限申请）
- 「涟漪织线」：local/desktop 指针 normalized 坐标、下按只产生一次效果、move 塑形、颜色/range/select/toggle/text、限量回收与静态停帧。
- 「一窗晨昏」：onEnv 与预览 env 消息接收真实或模拟时间、天气未知回退、选择色彩/密度/字幕，画布安全区与 DPR 上限。
- 预览 iframe 仅监听来自 parent 且 __ccwallScene===true 的 props/env/state。桌面用 ccwall.__v1 的回调，不要混用 DOM 和宿主点击，否则一次 down/click 可能重复响应。当前宿主仅转发桌面可交互场景的 down/move/up/click，移动采样约30ms；可以用 move 做轻量跟随，但没有独立全局 hover、滚轮或键盘 SDK。普通浏览器的 DOM 键盘只在该文档有焦点时有效，不是全局监听。
- env.safeArea 为 CSS 像素边缘留白 {top,right,bottom,left}，普通预览可能全0。monitorDevice/instanceKind 只读环境提示，不用于身份或永久跟踪。天气可能 null 或 simulated，不应伪造实时信息。
- 画布 CSS 坐标与 backing-store DPR 独立，高分屏合理限像素；目标 30/60 FPS 根据时间差推进，paused/hidden/pagehide 停绘制和计时、pageshow 恢复单一循环。局部参数校验后再使用。
- 代码预览是 sandbox iframe/srcdoc，不完整支持多文件工程相对资源。导入/保存真实本地副本后在试玩与桌面验辅助资源；不要宣称 iframe 沙盒就是绝对网络隔离。作品不要联网、放内容密钥或读取宿主隐私。
- 硬件观察/匿名频谱是另行声明、按宿主授权的数据能力；传统 audio 标签描述作品自己的发声，不等于获得硬件、频谱或麦克风权限。本两款模板不声明或使用任何硬件/音频能力；与后续宿主扩展无冲突。

## 作品素材与三维模型

从「代码工坊」的「素材」页签导入自己的文件，支持同时拖入多个。素材保存在作品的 index.html 中，保存再打开时自动还原到列表。预览中不需要原电脑路径或外部依赖。已有工程的相对路径文件不会自动转换。单个文件最多 16 MiB，合计 24 MiB，最多 32 个，不允许重名。未保存草稿超过浏览器存储限制或素材超过 3 MiB 时，请手动保存。

- 图片支持 PNG、JPG、WebP，声音支持 MP3、WAV、OGG，实际播放取决于系统 WebView 解码能力。点「插入」可生成标签，随后在 index.html 调整位置、大小等样式。点移除会清理未修改的自动标签，手写引用请自行同步修改。
- 模型支持内嵌二进制贴图的 GLB 2.0，最多 50 万三角面，暂不接受外部引用、Draco、Meshopt 或 KTX2。需要可用的 WebGL 2。一个作品可存多个模型，同时展示一个。停用后仍可自己用代码读取模型文件。
- 有动作的模型在下方显示时间轴。选择动作，拖动进度会暂停。前后各一帧按当前 30 或 60 帧档换算。精调时在进度条选好起点，点「起点」，拖到终点再点「循环到此」。暂停后打开「前后帧叠看」，青色代表前一帧，橙色代表后一帧。
- 直接导入一段声音即可配音，不必插入标签。在「精调」中停到指定画面，选择声音即可绑定该时刻。每段动作可绑定一个声音。「对齐」会把声音移到当前帧。播放进度经过该点时触发，拖动时不触发。声音跟随主机暂停、静音和音量。预览与桌面的静音开关相互独立。
- 选择的模型、起始动作、背景、整段循环、倍速和声音对点随作品保存。旋转视角、局部循环、骨骼显示和叠看仅用于检查。手工改写代码时不要复用 cc-studio-assets-v1 这个 ID 或嵌入打包后的播放器。
- 普通作品可以不导入任何素材。导入素材后，运行时会在作者脚本前提供 window.ccAssets。用 window.ccAssets.list() 获取文件名数组，window.ccAssets.url('窗景.png') 获取对应 data URL。文件不存在时返回空字符串。也可写 <img data-cc-asset="窗景.png" alt=""> 或 <audio data-cc-asset="脚步.wav" controls></audio>。
- 启用模型时，等待 ccmodelready 事件后使用 window.ccModel。clips 是按文件顺序排列的动作名数组，play(i) 从头播放下标为 i 的动作，play() 继续，pause() 暂停，seek(t) 暂停并定位到第 t 秒，resetView() 重置视角。纯静态模型没有动作，clips 为空数组。不会替未绑定的模型自动生成骨骼或步态。

示例，在网页或预览中轻触模型时轮播动作，拖动时继续旋转。桌面穿透点击使用宿主事件。

    function bindActions() {
      const m = window.ccModel
      if (!m || !m.clips.length) return
      let i = 0
      const next = () => m.play(i = (i + 1) % m.clips.length)
      if (window === window.parent && window.ccwall?.onPointer) {
        window.ccwall.onPointer(e => { if (e.event === 'click') next() })
      } else {
        let start = null
        window.addEventListener('pointerdown', e => { start = [e.clientX, e.clientY] })
        window.addEventListener('pointerup', e => {
          if (start && Math.hypot(e.clientX - start[0], e.clientY - start[1]) < 5) next()
          start = null
        })
      }
    }
    if (window.ccModel) bindActions()
    else window.addEventListener('ccmodelready', bindActions, {once:true})

模型播放器随作品内嵌 Three.js 和相应许可。发布作品前请检查自行导入的模型、动作、图片与声音能否再分发，保留需要的署名与来源。
