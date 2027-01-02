# 爬爬壁纸 · 第三方组件与致谢

本项目自有程序代码适用 GNU 通用公共许可证第三版（GPL-3.0-only）。随附 GPL-3.0.txt。下列组件有各自的许可、例外和版权声明。

## 本次使用的播放器

查看安装目录 licenses/PLAYER.txt。四行依次记录构建日期、动态库 SHA-256 指纹、对应声明目录、配对的源码指纹。unconfirmed 表示构建时未校验配套源码文件。资料指纹只标识校验过的归档，不保证逐字节重建。源码中保留两种版本供核查，实际发行按动态库的指纹选用其中一套。

| libmpv 构建 | 上游与配套说明 |
|---|---|
| 20261210 原版 | [Windows 构建](https://github.com/shinchiro/mpv-winbuild-cmake/releases/tag/20261210) · [mpv afd386480c](https://github.com/mpv-player/mpv/tree/afd386480c27e8556e9fdef503a9ca82ab754d4f) · [FFmpeg a08586ab61](https://github.com/FFmpeg/FFmpeg/tree/a08586ab61540afbf523538f6896af8969a22483)。player 内附 REVISIONS.tsv 版本依据、components.csv 组件列表、subrandr-vendor.csv 依赖表和 THIRD-PARTY-LICENSES.txt 合并声明，另保留 mpv、FFmpeg、GPL v2 与 Rubber Band 参考资料。对应的归集资料为 libmpv-20261210-x86_64-sources.tar.zst，包含 87 项输入的版本依据和构建工程。部分版本按缓存记录推定。详见 player/SOURCE-NOTES.md、SOURCE-CHECK.tsv 和 NOTICE-INDEX.tsv。另附 Rust 依赖补充声明 RUST-SUPPLEMENT.txt 与各目标的依赖表 RUST-TARGETS.tsv。 |
| 20261204 候选 | [Windows 构建](https://github.com/shinchiro/mpv-winbuild-cmake/releases/tag/20261204) · [配套源码和构建材料](https://github.com/getmydia/media_kit_hdr/releases/tag/libmpv-source-20261204)。player-1204 下的 REVISIONS.tsv、components.csv、THIRD-PARTY-LICENSES.txt 分别列出版本依据、组件和合并声明。 |

这两份构建分别使用不同的 mpv 和 FFmpeg 提交。请勿将一份的材料用于另一份。候选清单涵盖构建输入，含可选组件及编译工具。记录不表示全部输入均在最终程序内。Rubber Band 这份候选的 meson.build 标明 GPL-2.0-or-later，COPYING 提供第 2 版正文。Opus 模型文件单独列明，未据主程序许可推定模型有独立授权。

## 其他组件

| 组件 | 用途与声明 |
|---|---|
| Microsoft Edge WebView2 | 桌面网页界面，开发包和加载器 1.0.4402.50，见 WebView2 |
| zlib | 解压和校验，1.3.1，见 zlib |
| Vue、Vite 及 npm 依赖 | 版本和校验信息见 ui/package-lock.json、npm-inventory.csv 和 npm 子目录 |
| Three.js | 模型及三维场景，见 Three.txt |
| Ionicons 与 xicons | 界面图标，见 Ionicons-6.0.0.txt 和 xicons.txt |
| qrcode-generator | 二维码处理，见 npm/qrcode-generator-2.0.4.txt |

npm-inventory.csv 与 ui/package-lock.json 逐项对应。共 66 条记录，其中本轮 Windows x64 环境实装 40 项，另有 26 个平台可选包。开发工具不等同于运行时依赖。@rolldown/binding-win32-x64-msvc 的包元数据注明 MIT，未附独立许可文件，列出同版 rolldown 的正文及第三方说明供核对。图标封装与图标本身分开列明。WebView2 仅附加载器及其声明，浏览器运行时由系统环境提供。

安装目录 licenses/ASSETS.md 说明本公开工程中的插画和示例。用户通过通用导入功能取得的作品与服务仍适用各自的条款。
