# OTADisabler (iOS 27)

给 iOS 27 的 roothide 越狱做的一个屏蔽系统更新模块，用 Irisin 安装。装好之后「设置 → 通用 → 软件更新」会显示当前已是最新系统，桌面「设置」图标上的更新角标和设置里的更新提示也会一起消失。卸载以后更新提示照常回来。

思路来自 ichitaso 的 [OTADisabler for yalu](https://ichitaso.com/jailbreak/otadisabler-for-yalu/)，不过 iOS 27 上原来的做法已经行不通了，具体见下一节。

- 包名：`com.otadisabler.ios27`
- 架构：`iphoneos-arm64e`（roothide 布局，Irisin 直接装）
- 成品：`dist/OTADisabler_1.0.0_iphoneos-arm64e.deb`
- 我在 iDroid（iOS 27.2.1，roothide + Irisin 5.3.2）上装过、卸过、再装过，流程都走通了

## 为什么没有照搬旧做法

旧版 OTADisabler 干的事很简单：把 `/System/Library/LaunchDaemons` 里 `com.apple.mobile.softwareupdated.plist` 和 `com.apple.softwareupdateservicesd.plist` 改名，让这两个守护进程起不来。这招在 iOS 10 上够用，到 iOS 27 有两个问题。rootfs 封存了，roothide 改不了这些文件；而且我试过，光把服务停掉，系统照样能拿到更新信息并挂上角标。

现在的做法是把 MobileAsset 的更新目录指向 tvOS 的种子源，把更新受众（audience）也换成 tvOS 的。效果跟装一个 tvOS Beta 描述文件差不多，区别是不用装描述文件，也没人会告诉你它哪天过期。

扫描拿不到 iOS 更新之后，「设置」里那条「有可用的软件更新」提示和对应通知会被系统自己撤掉。iOS 27 的更新角标就是从 CoreFollowUp 里的这条提示来的，所以不用像老版本那样去改 SpringBoard 的 badge 方法。设置图标上可能还剩一两个别的角标（比如 iCloud 没登录的提醒），那跟系统更新无关，模块不会动它。

| 旧版 OTADisabler | 这个模块 |
| --- | --- |
| 重命名 `softwareupdated` / `softwareupdateservicesd` 的 LaunchDaemon plist | 把 `com.apple.MobileAsset` 的 `SoftwareUpdate`、`RecoveryOSUpdate`、`UpdateBrain` 等服务器地址指向 tvOS 17 Developer Seed，并把 `MobileAssetAssetAudience` 设为 tvOS 受众 |
| 删掉已经下载的 OTA 数据 | 删除 `MobileAsset_SoftwareUpdate*` 等 OTA 资源，清掉 `com.apple.softwareupdatesettings` 里的扫描缓存 |
| 用 Substrate 强行清角标 | 触发 `softwareupdateservicesd` 重新扫描，扫描结果变成「已是最新」后，系统自己撤掉 CoreFollowUp 里的更新提示和通知 |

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
6. 用 `uiopen --url 'prefs:root=General&path=SOFTWARE_UPDATE_LINK'` 打开设置里的软件更新页，触发 `softwareupdateservicesd` 重扫。页面停在「iOS is up to date」，更新提示和角标随后被系统清掉。

`otadisablerctl restore` 就是把上面的步骤倒过来：删键、清缓存和资源、重启守护进程、再扫一次，更新重新出现。`otadisablerctl status` 可以看当前是否在屏蔽状态。

维护脚本两种执行环境都能跑：roothide 的 vroot 里（`/usr/...` 就是 jbroot），以及 Irisin/dpkg 在 vroot 外执行（路径是 `/private/var/containers/Bundle/Application/.jbroot-*/usr/libexec/...`）。

## 怎么构建

需要 LLVM 20（clang 能编 `arm64e-apple-ios27.0`，`ld.lld` 走 Mach-O 驱动）和 Python 3。Windows 的 Git Bash 可以直接用 Windhawk 自带的 LLVM：

```bash
CL="/c/Program Files/Windhawk/Compiler/bin/clang-20.exe" \
LD="/c/Program Files/Windhawk/Compiler/bin/ld.lld.exe" \
bash tools/build.sh
```

跑完生成 `dist/OTADisabler_1.0.0_iphoneos-arm64e.deb`。`tools/build.sh` 里做了这些事：

- 先编几个空壳 dylib 当链接桩（`-undefined dynamic_lookup`），只为给产物写上正确的 `LC_LOAD_DYLIB`。
- `src/otadisablerctl.c` 编成 arm64e 可执行文件，`tools/sign.py` 写 ldid 风格的 ad-hoc 签名，并带上 `platform-application` 和 `com.apple.private.security.no-sandbox` 两个 entitlement。少了它们，`fork` 和 `posix_spawn` 会直接返回 EPERM。
- `src/guard.c` 编成 `OTADisabler.dylib`，同样是 arm64e、ad-hoc 签名，依赖 libSystem、libobjc、CoreFoundation 和 Foundation。
- `tools/mkdeb.py` 用 ar 加 tar.gz 打包。Windows 的 NTFS 记不住可执行位，所以文件权限是打包时按路径推出来的。

## 安装和卸载

把 `dist/OTADisabler_1.0.0_iphoneos-arm64e.deb` 丢给 Irisin 装就行，或者在有 root 的 shell 里 `dpkg -i`。Irisin 会执行包里的维护脚本，装完设置会自动跳到软件更新页。

```sh
/usr/libexec/otadisabler/otadisablerctl status   # 查看状态
dpkg -r com.otadisabler.ios27                     # 卸载并恢复更新
```

## iDroid 上的实测记录（2027-01-02，iOS 27.2.1）

屏蔽前：软件更新页显示 `iOS 27.3.1`（Unable to Download）；`CoreFollowUp/items.db` 里有「Software Update Available」这一条和对应通知；桌面设置角标是 `2 new items`，一条是更新，一条是 iCloud 的跟进项。

`dpkg -i` 之后：`otadisablerctl status` 显示 root 和 mobile 两个域的覆盖都写进去了，扫描缓存也清了。软件更新页显示 `iOS is up to date` / `iOS 27.2.1`，`items.db` 只剩 iCloud 那一条，设置角标变成 `1 new item`，就是 iCloud 的那条。

`dpkg -r` 之后：软件更新页重新扫出 `iOS 27.3.1`，`items.db` 里更新提示回来了，角标也恢复。

再 `dpkg -i` 一次：重新屏蔽。设备现在停在「已安装、已屏蔽」的状态。

顺便说一句，旧版 0.5 roothide 包用的那几个 `MobileAssetServerURL-*`、`MobileAssetAssetAudience`、`kBadgedForSoftwareUpdateKey` 键在 iOS 27 上仍然有效，这套模块基本是接着它往下做的。

## 几个要说明的地方

- 只动了 OTA 相关的路径，没去禁用 `com.apple.mobileassetd` 这类通用服务，字体、Siri 的资源下载不受影响。
- iDroid 这台机器上，系统自带的平台二进制（SpringBoard、设置等）不吃 `DYLD_INSERT_LIBRARIES`，ellekit 的 tweak 注入不进去。所以屏蔽和去角标全靠 `otadisablerctl`，`OTADisabler.dylib` 在 iDroid 上其实不会被加载。在能正常注入的 roothide 设备上，它会在 SpringBoard 和设置加载时把配置重新写一遍，只读写 CFPreferences，不 hook 任何方法，不会把 SpringBoard 搞崩。
- `uiopen` 来自 `uikittools`，roothide 的基础系统里都有。如果你的机器上没有，配置和缓存照样会处理，只是不会自动跳去软件更新页；手动打开一次「设置 → 通用 → 软件更新」，重扫完角标一样会清掉。

## 附：清掉 iCloud 那条角标

OTA 屏蔽好以后，设置图标上可能还剩一个 `1`。那是 Apple Account 的「Start Using iCloud」跟进项（`CoreFollowUp/items.db` 里 uuid 为 `com.apple.AAFollowUpIdentifier.StartUsing` 的记录），跟系统更新无关，模块不会去动它。正常设备上这条提醒会显示在设置首页，点进去选「Not Now」即可；但这台 iDroid 里 AppleAccountUI 的跟进扩展没有把它渲染成可点的行，设置里看不到，只能直接改数据库。

下面的路径是真实根目录 `/private/var/...`。如果你在 roothide 的 vroot shell 里操作（`/var` 指向 jbroot），要加 `/rootfs` 前缀，比如 `/rootfs/private/var/mobile/Library/CoreFollowUp/items.db`。

1. 先备份：

   ```sh
   cp -a /private/var/mobile/Library/CoreFollowUp/items.db /private/var/tmp/items.db.bak_ic
   ```

2. 结束 followupd，免得它把内存里的旧条目写回去：

   ```sh
   killall -9 followupd
   ```

3. 用 sqlite3 打开 `items.db`（可以在电脑上改好再传回去），删掉这条记录和它的关联行：

   ```sql
   DELETE FROM notifications WHERE item_id IN (SELECT id FROM items WHERE uuid = 'com.apple.AAFollowUpIdentifier.StartUsing');
   DELETE FROM actions WHERE item_id IN (SELECT id FROM items WHERE uuid = 'com.apple.AAFollowUpIdentifier.StartUsing');
   DELETE FROM items WHERE uuid = 'com.apple.AAFollowUpIdentifier.StartUsing';
   ```

4. 放回 `/private/var/mobile/Library/CoreFollowUp/items.db`，属主和权限保持 `501:501` / `644`：

   ```sh
   chown 501:501 /private/var/mobile/Library/CoreFollowUp/items.db
   chmod 644 /private/var/mobile/Library/CoreFollowUp/items.db
   ```

5. 再杀一次 followupd，然后 respring：

   ```sh
   killall -9 followupd
   sbreload        # 或 icli sb respring
   ```

6. 回到桌面，设置图标的角标就没了。

两个坑：followupd 在替换数据库前后都要杀，特别是替换之后那次，不然它缓存里的老条目会继续给 SpringBoard 报数，只 respring 是没用的。另外这里只是删掉当前记录，拦不住系统以后重新生成；如果账号刷新后又冒出来，照上面再来一遍，或者在设置里把 iCloud 启用。

## 许可

MIT，见 [LICENSE](LICENSE)。
