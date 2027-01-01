# OTADisabler (iOS 27)

给 iOS 27 的 roothide 越狱做的一个屏蔽系统更新模块，用 Irisin 安装。装好之后「设置 → 通用 → 软件更新」会显示当前已是最新系统，桌面「设置」图标上的更新角标和设置里的更新提示也会一起消失。顺手把 Apple Account 那条「Start Using iCloud」跟进项也清掉，设置图标不会再挂着它的角标。卸载以后更新提示照常回来。

思路来自 ichitaso 的 [OTADisabler for yalu](https://ichitaso.com/jailbreak/otadisabler-for-yalu/)，不过 iOS 27 上原来的做法已经行不通了，具体见下一节。

- 包名：`com.otadisabler.ios27`
- 版本：`1.1.0`
- 架构：`iphoneos-arm64e`（roothide 布局，Irisin 直接装）
- 成品：`dist/OTADisabler_1.1.0_iphoneos-arm64e.deb`
- 越狱源：`https://h1ddenadm1n.github.io/OTADisabler-iOS27/`（独立源），同时收录在综合源 `https://h1ddenadm1n.github.io/Irisin/`（在 Irisin 里添加任意一个源都能安装和升级，不用两个都加）
- 我在 iDroid（iOS 27.2.1，roothide + Irisin 5.3.2）上装过、卸过、再装过，流程都走通了

## 为什么没有照搬旧做法

旧版 OTADisabler 干的事很简单：把 `/System/Library/LaunchDaemons` 里 `com.apple.mobile.softwareupdated.plist` 和 `com.apple.softwareupdateservicesd.plist` 改名，让这两个守护进程起不来。这招在 iOS 10 上够用，到 iOS 27 有两个问题。rootfs 封存了，roothide 改不了这些文件；而且我试过，光把服务停掉，系统照样能拿到更新信息并挂上角标。

现在的做法是把 MobileAsset 的更新目录指向 tvOS 的种子源，把更新受众（audience）也换成 tvOS 的。效果跟装一个 tvOS Beta 描述文件差不多，区别是不用装描述文件，也没人会告诉你它哪天过期。

扫描拿不到 iOS 更新之后，「设置」里那条「有可用的软件更新」提示和对应通知会被系统自己撤掉。iOS 27 的更新角标就是从 CoreFollowUp 里的这条提示来的，所以不用像老版本那样去改 SpringBoard 的 badge 方法。更新角标清掉以后，设置图标上可能还剩一个 `1`，那是 Apple Account 的「Start Using iCloud」跟进项，跟系统更新无关；从 1.1.0 开始，模块会顺手把它也从 `CoreFollowUp/items.db` 里删掉，不需要再手动改数据库。

| 旧版 OTADisabler | 这个模块 |
| --- | --- |
| 重命名 `softwareupdated` / `softwareupdateservicesd` 的 LaunchDaemon plist | 把 `com.apple.MobileAsset` 的 `SoftwareUpdate`、`RecoveryOSUpdate`、`UpdateBrain` 等服务器地址指向 tvOS 17 Developer Seed，并把 `MobileAssetAssetAudience` 设为 tvOS 受众 |
| 删掉已经下载的 OTA 数据 | 删除 `MobileAsset_SoftwareUpdate*` 等 OTA 资源，清掉 `com.apple.softwareupdatesettings` 里的扫描缓存 |
| 用 Substrate 强行清角标 | 触发 `softwareupdateservicesd` 重新扫描，扫描结果变成「已是最新」后，系统自己撤掉 CoreFollowUp 里的更新提示和通知；另外单独删掉 iCloud 的「Start Using iCloud」跟进项，让设置图标角标归零 |

## 包里有什么

```
DEBIAN/control                          包信息（Depends: firmware (>= 27.0), roothide）
DEBIAN/postinst                         调用 otadisablerctl apply
DEBIAN/prerm                            调用 otadisablerctl restore
DEBIAN/postrm                           空，清理已经在 prerm 里做完
usr/libexec/otadisabler/otadisablerctl  核心控制工具（arm64e，带 platform-application 权限签名）
usr/lib/TweakInject/OTADisabler.dylib   运行时加固 tweak，ellekit 注入 SpringBoard 和设置用
usr/lib/TweakInject/OTADisabler.plist   Filter: com.apple.springboard, com.apple.Preferences
usr/share/doc/otadisabler/README.md
```

`otadisablerctl apply` 会把下面几件事做一遍：

1. 分别以 root 和 mobile（子进程 `setuid(501)`）的身份往 `com.apple.MobileAsset` 写配置：4 个 `MobileAssetServerURL-*` 键指向 `https://mesu.apple.com/assets/tvOS17DeveloperSeed`，`MobileAssetAssetAudience` 设为 `0e718292-408a-463d-bcc5-8ffc4bdeaabf`，`MobileAssetSUAllowOSVersionChange` 和 `MobileAssetSUAllowSameVersionFullReplacement` 设成 false。
2. 两个用户的 `com.apple.Preferences` 里，`kBadgedForSoftwareUpdateKey` 和 `kBadgedForSoftwareUpdateJumpOnceKey` 设成 false。
3. 删掉 mobile 的 `com.apple.softwareupdatesettings` 里三个扫描缓存键：`SUCachedScanResults`、`SUCachedScanResultsFingerprint`、`SUCachedScanResultsTTL`。
4. 清掉 `/var/MobileSoftwareUpdate/MobileAsset/AssetsV2/` 下 `com_apple_MobileAsset_SoftwareUpdate`、`...SoftwareUpdateDocumentation`、`...PSUSConfig_AutoAssetSetTargets` 三个目录。
5. `killall -9 mobileassetd softwareupdateservicesd`，再 `killall Preferences`，让守护进程重读配置。
6. 如果 `CoreFollowUp/items.db` 里还有 `com.apple.AAFollowUpIdentifier.StartUsing`（也就是「Start Using iCloud」）这一条，模块会先把数据库备份成同目录下的 `items.db.otadisabler.bak`，用系统 dyld 缓存里的 libsqlite3 删掉这条及其关联的 notifications/actions，把属主改回 `501:501`、权限 `644`；杀掉 `followupd` 后 respring，让 SpringBoard 重新读角标数。
7. 用 `uiopen --url 'prefs:root=General&path=SOFTWARE_UPDATE_LINK'` 打开设置里的软件更新页，触发 `softwareupdateservicesd` 重扫。页面停在「iOS is up to date」，更新提示和角标随后被系统清掉。

`otadisablerctl restore` 只负责恢复系统更新：删键、清缓存和资源、重启守护进程、再扫一次，更新重新出现。它不会把 iCloud 那条跟进项塞回去，删掉就删掉了。`otadisablerctl status` 可以看当前屏蔽状态和 iCloud 跟进项是否还在。如果以后账号状态变化，系统又自己生成了一条「Start Using iCloud」，角标重新冒出来，跑一次 `otadisablerctl clear-icloud-badge` 就行，不用再手动开数据库。

维护脚本两种执行环境都能跑：roothide 的 vroot 里（`/usr/...` 就是 jbroot），以及 Irisin/dpkg 在 vroot 外执行（路径是 `/private/var/containers/Bundle/Application/.jbroot-*/usr/libexec/...`）。

## 怎么构建

需要 LLVM 20（clang 能编 `arm64e-apple-ios27.0`，`ld.lld` 走 Mach-O 驱动）和 Python 3。Windows 的 Git Bash 可以直接用 Windhawk 自带的 LLVM：

```bash
CL="/c/Program Files/Windhawk/Compiler/bin/clang-20.exe" \
LD="/c/Program Files/Windhawk/Compiler/bin/ld.lld.exe" \
bash tools/build.sh
```

跑完生成 `dist/OTADisabler_1.1.0_iphoneos-arm64e.deb`。`tools/build.sh` 里做了这些事：

- 先编几个空壳 dylib 当链接桩（`-undefined dynamic_lookup`），只为给产物写上正确的 `LC_LOAD_DYLIB`。控制工具用到 libSystem、CoreFoundation 和 libsqlite3，libsqlite3 在系统的 dyld 共享缓存里，运行时直接解析。
- `src/otadisablerctl.c` 编成 arm64e 可执行文件，`tools/sign.py` 写 ldid 风格的 ad-hoc 签名，并带上 `platform-application` 和 `com.apple.private.security.no-sandbox` 两个 entitlement。少了它们，`fork` 和 `posix_spawn` 会直接返回 EPERM。
- `src/guard.c` 编成 `OTADisabler.dylib`，同样是 arm64e、ad-hoc 签名，依赖 libSystem、libobjc、CoreFoundation 和 Foundation。
- `tools/mkdeb.py` 用 ar 加 tar.gz 打包。Windows 的 NTFS 记不住可执行位，所以文件权限是打包时按路径推出来的。

## 安装和卸载

### 通过 Irisin 添加源（推荐，能跟着更新）

这个包同时发布在两个 Irisin 越狱源里，**任选一个添加即可，不要两个都加**：

| 源 | 地址 | 说明 |
| --- | --- | --- |
| 综合源 Irisin（推荐） | `https://h1ddenadm1n.github.io/Irisin/` | 一个源里同时收录 OTADisabler (iOS 27)、Filza 5.0.1-8 和 Filza-Crack |
| 独立源 OTADisabler-iOS27 | `https://h1ddenadm1n.github.io/OTADisabler-iOS27/` | 只收录本包，版本更新通常先发到这里 |

1. 打开 Irisin，切到 **Repositories（源）**，点 **Add Repository**，把上面任意一个地址粘进去保存：

   ```
   https://h1ddenadm1n.github.io/Irisin/
   ```

   （只想要屏蔽更新、不加综合源的话，换成 `https://h1ddenadm1n.github.io/OTADisabler-iOS27/` 即可。）

2. 刷新源，在源里点 **OTADisabler (iOS 27)**，进 `All` 找到包，点 **INSTALL**，确认后到队列页点 **Execute**。用综合源的话，同一个源里还能看到 **Filza File Manager (64-bit only)** 和 **Filza-Crack**。
3. 装完会自动跳到软件更新页，iCloud 那条角标也会一起清掉。
4. 以后源里发了新版本，Irisin 会直接提示升级，在队列里执行一次就行。两个源的源地址不同，Irisin 会把它们当成两个源；装了哪个源就等哪个源的更新，另一个源的更新提示忽略即可。

两个源都是用 GitHub Pages 托管的（各自仓库的 `gh-pages` 分支）：综合源首页是 <https://h1ddenadm1n.github.io/Irisin/>，独立源首页是 <https://h1ddenadm1n.github.io/OTADisabler-iOS27/>，里面都有复制源地址的按钮和直接下载 deb 的链接。

### 手动安装 deb

把 `dist/OTADisabler_1.1.0_iphoneos-arm64e.deb` 丢给 Irisin 装也行，或者在有 root 的 shell 里 `dpkg -i`。Irisin 会执行包里的维护脚本。

```sh
/usr/libexec/otadisabler/otadisablerctl status              # 查看状态
/usr/libexec/otadisabler/otadisablerctl clear-icloud-badge  # 只清 iCloud 那条角标
dpkg -r com.otadisabler.ios27                                # 卸载并恢复更新
```

## 怎么更新越狱源

源是仓库里的 `gh-pages` 分支直接生成的，不需要手动改 `Packages` / `Release`。发新版时改 `package/DEBIAN/control` 里的 `Version`，然后：

```bash
bash tools/build.sh
bash tools/publish_repo.sh
```

`tools/mkrepo.py` 会从 `dist/OTADisabler_<版本>_iphoneos-arm64e.deb` 里读 control，生成 `Packages`、`Packages.gz`、`Packages.bz2`、`Release`（带 MD5/SHA1/SHA256/SHA512 校验）和首页 `index.html`；`tools/publish_repo.sh` 把生成的站点提交并推到 `gh-pages` 分支，GitHub Pages 会自己重新发布。仓库的 Pages 设置是 `gh-pages` 分支根目录，不需要再配别的东西。

综合源 <https://h1ddenadm1n.github.io/Irisin/> 在另一个仓库（`H1DDENADM1N/Irisin`）维护，新版本要同步过去时，把同一个 deb 复制到那个仓库的 `packages/`（替换该包旧版本），再在那边跑 `bash tools/publish_repo.sh` 即可。

## iDroid 上的实测记录（2027-01-02，iOS 27.2.1）

屏蔽前：软件更新页显示 `iOS 27.3.1`（Unable to Download）；`CoreFollowUp/items.db` 里有「Software Update Available」这一条和对应通知；桌面设置角标是 `2 new items`，一条是更新，一条是 iCloud 的跟进项。

装 1.0.0 之后：`otadisablerctl status` 显示 root 和 mobile 两个域的覆盖都写进去了，扫描缓存也清了。软件更新页显示 `iOS is up to date` / `iOS 27.2.1`，`items.db` 只剩 iCloud 那一条，设置角标变成 `1 new item`。

`dpkg -r` 之后：软件更新页重新扫出 `iOS 27.3.1`，`items.db` 里更新提示回来了，角标也恢复。

1.1.0 的验证：先把旧的 `items.db` 备份还原回去，杀 `followupd` 并 respring，桌面设置角标回到 `1 new item`。然后 `dpkg -i` 升级到 1.1.0，维护脚本跑完 `items.db` 里 items 清空，同目录生成 `items.db.otadisabler.bak`，设置角标变成空；软件更新页显示 `iOS is up to date` / `iOS 27.2.1`。单独执行 `/usr/libexec/otadisabler/otadisablerctl clear-icloud-badge` 也同样能把 `1` 清掉，状态输出 `iCloud follow-up badge : cleared`。

越狱源也实测过：在 Irisin 里添加 `https://h1ddenadm1n.github.io/OTADisabler-iOS27/` 后源里出现 `OTADisabler (iOS 27)` 1.1.0；从源里把包 Remove 掉（`prerm` 正常恢复更新），再点 INSTALL → Confirm → 队列里 Execute，Irisin 下载并装回 1.1.0，`postinst` 正常执行，软件更新页回到 `iOS is up to date`，iCloud 角标也一起清掉了。设备现在停在「1.1.0 已安装、更新已屏蔽、角标已清空」的状态。

综合源 <https://h1ddenadm1n.github.io/Irisin/> 也已收录本包：线上 `Packages` 中可见 `com.otadisabler.ios27` 1.1.0，首页显示共 3 个包，从该源下载的 deb 的 SHA-256 与本地构建产物一致。

顺便说一句，旧版 0.5 roothide 包用的那几个 `MobileAssetServerURL-*`、`MobileAssetAssetAudience`、`kBadgedForSoftwareUpdateKey` 键在 iOS 27 上仍然有效，这套模块基本是接着它往下做的。

## 几个要说明的地方

- 只动了 OTA 相关的路径，没去禁用 `com.apple.mobileassetd` 这类通用服务，字体、Siri 的资源下载不受影响。
- iCloud 那条跟进项是直接删数据库记录，删之前会在同目录留一份 `items.db.otadisabler.bak`，想还原把它拷回 `items.db` 再杀 `followupd`、respring 即可。它和系统更新无关，卸载模块不会恢复它；系统以后要是重新生成，用上面那个 `clear-icloud-badge` 子命令再清一次。
- iDroid 这台机器上，系统自带的平台二进制（SpringBoard、设置等）不吃 `DYLD_INSERT_LIBRARIES`，ellekit 的 tweak 注入不进去。所以屏蔽和去角标全靠 `otadisablerctl`，`OTADisabler.dylib` 在 iDroid 上其实不会被加载。在能正常注入的 roothide 设备上，它会在 SpringBoard 和设置加载时把更新配置重新写一遍，只读写 CFPreferences，不 hook 任何方法，不会把 SpringBoard 搞崩；iCloud 那条角标不在它的处理范围里，还是由 `otadisablerctl` 安装时或手动清理。
- `uiopen` 和 `sbreload` 都来自 `uikittools`，roothide 的基础系统里都有。如果你的机器上没有，配置和缓存照样会处理，只是不会自动跳去软件更新页或自动 respring；手动打开一次「设置 → 通用 → 软件更新」、再 respring 一下，效果一样。

## 许可

MIT，见 [LICENSE](LICENSE)。
