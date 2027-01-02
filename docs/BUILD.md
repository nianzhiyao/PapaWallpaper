# 从源码构建 Windows 版本

## 工具

在 Windows x64 安装 Visual Studio C++ 桌面生成工具及 Windows SDK、CMake 3.20 以上、Ninja、PowerShell 7、Node.js 和 npm、Python 3.10 以上。Windows 的 tar 需要支持 7z，curl 用于取依赖。运行软件需要 WebView2 运行时。测试使用 Node.js 24、npm 11、Python 3.12。建议解压到短路径。编译 64 位版本用 x64 Native Tools Command Prompt，编译 32 位版本用 x86 Native Tools Command Prompt。两种架构各用一份干净的源码。构建脚本会根据终端选取对应的 WebView2 加载器和播放器，x86 使用 20261210 的 i686 版本。x86 文件名会多出 -x86。

## 一次完整构建

~~~powershell
pwsh -NoProfile -File ./build.ps1
~~~

脚本从 tools/restore.ps1 指定的地址取得 WebView2、zlib、mpv。安装依赖前逐件核对 SHA-256 文件摘要，摘要不一致会停下。经过 npm 锁文件安装、前端测试、打包、CMake 编译和资源复制后，tools/pack.py 只收集运行时文件。可到 out/build 检查程序，在 out 找到安装包。每次正式打包用一份全新源码，避免已生成资源混入下一版。

若已准备好上述三份原始依赖文件，并为相同平台准备了 npm 缓存，可指定路径离线构建。

~~~powershell
pwsh -NoProfile -File ./build.ps1 -Offline -Archives D:/archives
~~~

## 免安装压缩包

要构建免安装版，在一份干净的源码中运行以下命令。

~~~powershell
pwsh -NoProfile -File ./build.ps1 -Portable
~~~

社区版生成 `out/LocalCanvas-0.1.40-portable.zip`。在下方官方公测版的编译命令中加上 `-Portable` 会生成 `out/PapaWallpaper-0.1.40-portable.zip`。不加此参数时仍生成安装程序。下文的安装包校验命令适用于 EXE。

请把压缩包全部解压到一个空目录，再双击主程序。首次正常启动时会为当前用户创建带有「免安装版」字样的桌面快捷方式。已有同名快捷方式会保留，手动删除后也不会反复创建。相同品牌的安装版和免安装版共用本机当前用户的图库与偏好设置。

## 发布维护者

原项目维护者使用 -Official 选择原始品牌与官网 stable 正式通道。追加 -UpdateChannel beta 编译公测版，追加 -UpdateChannel dev 编译内测版。三个通道独立检查，安装到同一目录会切换通道。公开工程包含极光天气时钟和底图互动特效画布两件示例，安装版和免安装版的完整作品阵容见项目首页。默认社区构建不使用官方更新。

运行 python -B tools/check.py 检查原始树，带上安装包路径会再检查压缩内容。例如下列命令。

~~~powershell
python -B tools/check.py out/LocalCanvas-Setup-0.1.40.exe
~~~

构建工具按清单引入 mpv 预编译文件。此流程可以重新生成客户端，不能代替播放器全部组件的对应源码。对外发布时请准备与实际发布物一致的许可、源文件和构建资料。

## Microsoft Store 包

从当前 main 分支准备两份源码，分别放到相邻的 store-x64 和 store-x86 目录。请在各自架构的开发者终端中进入对应目录，分别运行下面的命令。每次构建都会在 out 中生成 payload.zip。

~~~powershell
pwsh -NoProfile -File ./build.ps1 -Official -Store -UpdateChannel beta
~~~

打开装有 Windows SDK 和 MakeAppx 的 64 位开发者终端，进入 store-x64 目录。下面的命令用测试标识组装 MSIXBundle，输出目录必须是新目录。

~~~powershell
pwsh -NoProfile -File ./tools/New-StorePackage.ps1 -X64 . -X86 ../store-x86 -Output ../store-preview -Preview
~~~

测试包只用于检查结构。向商店提交时，维护者需要将 -Preview 换成合作伙伴中心「产品标识」里的 -IdentityName、-Publisher 和 -PublisherDisplayName，并为 -Output 选择新目录。产品版本为 0.1.40，商店包使用 1.0.40.0。商店版适用于 Windows 10 版本 2004 及以上的桌面设备，更新由 Microsoft Store 管理。开机启动使用系统 StartupTask，默认关闭。

## 版本与播放器选择

原版名称为爬爬壁纸。默认社区构建读取 ccwall/COMMUNITY_NOTES.json。官方构建单独读取 ccwall/RELEASE_NOTES.json。发布改版前请在社区版本说明中标明实际维护方、日期和修改事项。

- 现用版 20261210 可通过 -PlayerSource 传入 libmpv-20261210-x86_64-sources.tar.zst 校验并记录配套资料。播放器基线与候选通过 -Player 选择，详见[来源、恢复与未决项](PLAYER.md)。没有同时混装两套动态库或两套播放器声明的选项。
