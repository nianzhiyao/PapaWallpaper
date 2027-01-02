# Windows x64 播放器材料复核

适用于 20261210 标准 x86_64 版。下载 [Windows 构建](https://github.com/shinchiro/mpv-winbuild-cmake/releases/tag/20261210) 时选 mpv-dev-x86_64-20261210-git-afd386480c.7z。复核的动态库 SHA-256 为 0cdea144d82472c0fa7b74e6184d30cbea123d2bcad9f4f8dec9bded4fccb62a。接口文件为 include/mpv/client.h。两者均从同一上游开发包取出。

客户端源码之外，另取 libmpv-20261210-x86_64-sources.tar.zst。该归集包包含构建脚本、补丁、依赖源码和许可文件。SHA-256 为 6ab8bf1745d1a9cafe699c1bf6cad7e32ce0cc8f888ec3464a8da0788a8520f3。可用 Get-FileHash 核对文件，然后在独立 Linux 工作目录中按归档根目录 README.md 操作。prepare.sh 会修改工作副本。构建工具和下文所列可选数据另取。

## 版本依据

[原构建任务](https://github.com/shinchiro/mpv-winbuild-cmake/actions/runs/48435676886/job/148773759791)采用构建工程 [75033c1](https://github.com/shinchiro/mpv-winbuild-cmake/tree/75033c1e5b207aee88d0c44a5839331ba64dfb5d)。[mpv](https://github.com/mpv-player/mpv/tree/afd386480c27e8556e9fdef503a9ca82ab754d4f)与 [FFmpeg](https://github.com/FFmpeg/FFmpeg/tree/a08586ab61540afbf523538f6896af8969a22483) 均按构建记录取源。SOURCE-CHECK.tsv 逐项列出 87 项输入的依据。REVISIONS.tsv 保留原记录。

| 依据 | 数量 | 如何理解 |
| --- | ---: | --- |
| run-1428 至 run-1433 | 41 | 由目标任务及之前更新缓存的任务留下版本记录 |
| log-04+cache | 23 | 沿用此前记录的版本和缓存链 |
| cache-branch-evidence | 15 | 12 项分支头一致，另 3 项参考主线推送或提交日期。详见归档 BRANCHES.json |
| curl-equivalent-code | 1 | 两个候选版本仅有项目管理配置差异，无法确定历史缓存中的唯一提交 |
| recipe | 7 | 由固定提交或下载文件校验值指定，其中一项为 Opus 可选输入 |

对照上述版本，86 项提供了源码或原始压缩文件。构建工程另有 173 个文件。对照采用 Git 文件树、带版本的上游归档或构建配方的校验值。SOURCE-CHECK.tsv 中 line_endings_only 表示换行符差异，input_hash_sha256 只在有对应下载件校验记录时填写。共 111 个文件仅换行不同。subrandr 的 Cargo 本地依赖和离线配置单独核对。[curl 两版](https://github.com/curl/curl/compare/c04189523cb848922d7ea03898b525cfffe3bc9c...24ff74fa8db2dd84b2acd190a1bcc04b7d69e1e7) 只有 .github/labeler.yml 变化。

**可验证的范围**　上述比较可复核归档和所选版本的关系。上游使用缓存与可变分支，未取得当次构建的完整依赖锁定记录。尚未从零重编此 DLL，也没有证明所有推定提交都被历史构建选中。请勿将本材料描述为上游发布的完整源码快照或可逐字节复现的构建。

## 子模块与单独下载项

下列五项是 Git 子模块指针。每个父项目的 recipe/packages 配方都明确设有 GIT_SUBMODULES ""。Avisynth 只取头文件。libbluray 依赖单独构建的 libudfread，libzimg 使用单独选定的 graphengine。两处 googletest 位于测试目录。

| 子模块指针 | 父仓库记录的提交 |
| --- | --- |
| avisynth-headers/filesystem | 3f1c185ab414e764c694b8171d1c4d8c5c437517 |
| graphengine/test/googletest | e2239ee6043f73722e7aa812a459f54a28552929 |
| libbluray/contrib/libudfread | 139a2194525f2745b98a98e4d8fa627d07440176 |
| libzimg/graphengine | 308d3735b05d99a1d792b82351be71b8ffc9a46b |
| libzimg/test/extra/googletest | 6910c9d9165801d8827d628cb72eb7ea9dd538c5 |

Opus 的 [Xiph 上游数据](https://media.xiph.org/opus/models/opus_data-8a07d57c4fce6fb30f23b3e0d264004e04f1d7b421f5392ef61543d021a439af.tar.gz) SHA-256 为 8a07d57c4fce6fb30f23b3e0d264004e04f1d7b421f5392ef61543d021a439af，共 165994834 字节。已对照构建配方验证原件。原配方在配置前复制其中的 C 和 H 文件，因此直接照配方运行可能触发下载。需要离线构建时可先从上游将同名原件放到 packages/opus-dnn/ 并核对摘要。归集包不附该数据。所选 Opus 源树 meson_options.txt 中 deep-plc、dred、osce 默认关闭，recipe/packages/opus.cmake 没有打开它们。按 dnn/meson.build 的条件该配置使用空的 dnn_lib。数据包未附独立许可文件，不能据此推定模型训练数据可以单独分发。

## 如何查看许可

- NOTICE-INDEX.tsv 列出 788 处来源与摘要，section 对应 THIRD-PARTY-LICENSES.txt 的 434 段正文。标记 header 指文件头的声明，! 表示压缩包内路径。每项已对照归档内容。
- subrandr-vendor.csv 记录 255 个包。Cargo.lock 的 registry 校验值及本地依赖清单逐个核对。RUST-TARGETS.tsv 的 under_vendor 列对应原声明文件数，三个平台列以 1 表示该依赖出现在所列默认依赖树中。
- 232 个包本身有声明文件。其余 23 项中，22 项按 .cargo_vcs_info.json 的提交补齐了原始许可正文。dispatch 0.2.0 的清单列出作者 Steven Sheldon 和 MIT，原包与对应提交均没有独立许可文件。RUST-SUPPLEMENT.txt 标出了这项的依据与标准条款。
- 在归集包的 packages/subrandr 下执行以下命令。两个 Windows 目标各选入 47 个 vendor 包，Linux 构建工具选入 35 个。三棵树合计 76 个不同的 vendor 包，均已有原始声明。结果描述指定目标和默认选项下的依赖解析，不能代替链接器清单。

    cargo tree --offline --locked -p subrandr -e normal,build --target x86_64-pc-windows-gnullvm --prefix none
    cargo tree --offline --locked -p subrandr -e normal,build --target x86_64-pc-windows-gnu --prefix none
    cargo tree --offline --locked -p xtask -e normal,build --target x86_64-unknown-linux-gnu --prefix none

归集包保留了原项目的测试数据、密钥测试样本和工具。请使用独立目录，仅按需要检查与构建源码，切勿将测试密钥用于真实服务。
