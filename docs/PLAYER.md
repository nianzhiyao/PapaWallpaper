# 播放器来源与复核

程序通过 libmpv 播放视频。tools/player-lock.json 记载原始下载地址、归档和动态库指纹、头文件及声明文件指纹。tools/restore.ps1 在本机取出受核验的文件。tools/check.py 独立检查源码，另可在发行物生成后核对安装内容。

## 32 位和 64 位播放器

v0.1.40 标签对应首次发布的 x64 源码。当前 main 分支也支持 x86，使用同日 shinchiro 构建的 i686 版。两个架构的归档和 DLL 分别校验，具体地址和摘要见 [player-lock.json](../tools/player-lock.json)。下文记录的源码资料包针对 x64。x86 构建不使用该包，也不接受把该包传给 -PlayerSource。

## 版本和配套资料

| 日期 | mpv | FFmpeg | 对应资料 |
|---|---|---|---|
| 20261210 | afd386480c | a08586ab61 | 当前版本。按上游任务、缓存记录与仓库历史归集了 87 项构建输入。详见下文。 |
| 20261204 | 97f1d50712 | 2c28a8c9aa | 同项目、同架构、不同提交。提供 [getmydia 归集的源码](https://github.com/getmydia/media_kit_hdr/releases/tag/libmpv-source-20261204)及对应指纹。 |

### 现用版 20261210

发行附件为 libmpv-20261210-x86_64-source-kit.zip。先解开 ZIP，再校验其中的 .tar.zst。ZIP 还包含同批 mpv.exe 的文件对照记录、Speex 补充源码、FFmpeg 补充头文件、构建生成文件的模板索引和许可说明。详见附件内 README.md。调试记录属于同批 EXE，无法代替 DLL 的独立调试文件或完整的构建锁定记录。

与安装程序一起提供的播放器资料文件为 `libmpv-20261210-x86_64-sources.tar.zst`，应核对 SHA-256 为 `6ab8bf1745d1a9cafe699c1bf6cad7e32ce0cc8f888ec3464a8da0788a8520f3`。可将该文件的路径作为 `-PlayerSource` 传入构建脚本。脚本校验后会将文件摘要写入 licenses/PLAYER.txt 第四行。普通开发者构建不需要下载此资料，未传入时该行标为 `unconfirmed`。

资料按 [上游 x64 构建记录](https://github.com/shinchiro/mpv-winbuild-cmake/actions/runs/48435676886/job/148773759791)追溯整理。版本见 REVISIONS.tsv，构建任务见 BUILD-CHAIN.tsv，补丁和构建方法见 recipe 及归档说明。上游未提供完整的版本锁定记录。curl 的两个候选提交仅有项目管理文件差异。归集版选用 24ff74fa，无法据此断定上游缓存的唯一提交。未启用的 Opus 可选模型保留下载配方和摘要，数据文件需按配方另取。尚未独立完成播放器的离线重建。资料摘要用于核对文件一致性。

### 备选版 20261204

需要测试候选时，在全新的工作副本使用 -Player 20261204，并通过 -PlayerSource 指定原始 libmpv-source-20261204.tar.xz 或事先把该文件放到 -Archives 所指目录。脚本只校验源码，不把大文件装入客户端，不代替独立重建。无此文件、内容不符或把候选资料传给原版均停止。

### 候选的可追溯性

1. 7z 与 [shinchiro 发布件](https://github.com/shinchiro/mpv-winbuild-cmake/releases/tag/20261204) 的 SHA-256 一致。包中的 include/mpv/client.h 与候选源码中的头文件相同。
2. 源码归档中 recipe 为构建工程 75033c1e5b207aee88d0c44a5839331ba64dfb5d，包含 18 份补丁或差异文件。packages 共 87 个组件目录，版本与来源见 REVISIONS.tsv。提供者从日志核对 63 项，构建脚本固定 7 项，另 16 项依据分支未变化推定，curl 依据二进制线索推定。记录按提供者口径分类。
3. 组件声明来自归档里的许可文件、版权说明、源码头及相关子依赖。Opus 的模型下载件与脚本中固定的摘要一致。未见其单独授权文本，仍需对照 [Opus 授权](https://opus-codec.org/license/) 和实际构建选项，确认是否包含相关权重以及再分发条件。
4. 重建前先阅读源码归档根目录的 README、prepare.sh 和 recipe/README.md。仅在隔离环境对副本操作。按归集者说明使用 x86_64、clang 和归档内 packages，避免运行会更新版本的任务。工具链另取。保留构建输出和实际输入记录，与目标文件逐项对照。
5. 本轮未重建播放器。导出名称一致和本地试播通过，只能证明已测的调用与片段可用。硬件加速、声音、连续切换、长时间播放等需要在选定版本上另验。

## 对外提供文件前

依据实际采用的 [GNU GPL 第三版第 1、6 条](https://spdx.org/licenses/GPL-3.0-only.html)，通过网络提供受该条款约束的目标程序时，应确保使用者能同时方便地取得对应源码、适用补丁及构建和安装脚本。建议在下载页同时列出客户端源码、对应播放器源码、版本表及校验信息，并确认第三方文件的分别许可。仅指向项目首页、主程序提交或另一版播放器的源码均不足以核对实际构建。另参考 [FFmpeg 许可页面](https://ffmpeg.org/legal.html)。

## 20261210 的第三方声明

[组件版本表](../notices/player/REVISIONS.tsv)来自归集资料。87 项构建输入中含 86 项源码或上游归档。额外一项 opus-dnn 是可选的数据文件，归集资料保留了原始下载地址与校验值。Opus 的 deep-plc、dred 和 osce 选项在该配方中均默认关闭。构建脚本仍可能请求该文件，离线准备时请查看归档说明。

从这份归集资料中提取了 788 处许可、版权、作者或文件头声明。按原始字节去重后合并为 434 段，保留原始路径。参阅 [组件表](../notices/player/components.csv)和[合并文本](../notices/player/THIRD-PARTY-LICENSES.txt)。开发工具与可选平台依赖也在此范围内。

[Rust 依赖表](../notices/player/subrandr-vendor.csv)记录了 255 项包。232 项在包内找到独立声明文件，22 项根据仓库的对应提交补齐。dispatch 0.2.0 按 Cargo.toml 保留作者与 MIT 声明，附标准条款。详见[版本依据及复核方法](../notices/player/SOURCE-NOTES.md)、[补充文本](../notices/player/RUST-SUPPLEMENT.txt)及[各目标依赖表](../notices/player/RUST-TARGETS.tsv)。清单范围大于 Windows 实际链接范围。各组件仍以自身条款为准。
