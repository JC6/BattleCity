# 坦克大战 · Battle City

项目复刻 Nintendo Switch 英文《南梦宫博物馆档案 Vol. 2》收录的《坦克大战》。从入口直接启动《坦克大战》，支持 Web 键盘和 Android TV 手柄。

Web 与 Android TV 共用一张由 cc65 编译的 NES 卡带。Web 使用 JSNES 3.1.0，Android TV 使用 MAME。游戏包含单人、同机双人、35 张地图和 Construction 编辑器。开场、引擎、射击和爆炸由卡带的四个 NES 声道播放。本版本的还原进度、官方参考和测试结果见[复刻验收记录](runtime/cartridge/README.md)和[英文 Switch 画面对照](runtime/cartridge/switch-comparison.md)。

| 目标 | 从仓库根目录构建 | 产物 |
| --- | --- | --- |
| Web | `npm ci --prefix web --ignore-scripts && bash tools/build-mame-runtime.sh web` | `build/mame-runtime/web/battlecity-web.zip` |
| Android TV（32 位 ARM，Android 14 及以上） | `bash tools/build-mame-runtime.sh android` | `runtime/android/build/outputs/apk/debug/BattleCity-debug.apk` |

Android TV 2.1.0（版本代码 3）的应用 ID 为 `org.jiangc.bc`。电视横幅只显示坦克，系统应用名在中文环境中为「坦克大战」，其他语言为 Battle City。从 GitHub Actions 下载 `game-tv-armeabi-v7a`，解压后安装 `tv-armeabi-v7a.apk`。

如果电视上还装着 `org.jiangc.bc.runtime`，桌面可能出现两个同名入口。两个应用的存档和设置相互独立，安装时不会迁移或删除原有数据。覆盖安装同一应用需要签名一致。

Web 版下载 `game-web`，解压其中的 `BattleCity-Web.zip`，通过 HTTPS 或本机 HTTP 服务打开。页面预加载游戏，按一次 Enter 启动。首次加载的资源合计小于 1 MB，服务器可开启 gzip 或 Brotli 进一步减少传输量。下载中断会自动重试，也可以按 Enter 重试。

首次完整缓存后，重开原网址可以离线游玩。新版本通过完整性检查且旧标签页全部关闭后生效。建议让 `index.html` 与 `offline.js` 每次重新验证，`core/` 下文件可长期缓存。Web 存档按卡带区分，旧版 MAME 网页存档不能在新版读取。电视存档不受影响。

WASD 移动，J 或 K 开火。游戏与系统菜单保留英文。Android TV 支持通用手柄、Switch Pro 和配对 Joy-Con。

## 操作

| 操作 | Web 键盘 | Android TV 手柄 |
| --- | --- | --- |
| 移动 | 1P 用 WASD，2P 用方向键 | 各自手柄的方向键 |
| 射击或绘制 | 1P 用 J / K，2P 用 N / M | A / B |
| 选择模式、开始或暂停 | 右 Shift 切换模式，Enter 确认 | Select 切换模式，Start 确认 |
| 存档、读档和显示设置 | Esc | 左肩键 |
| 直接回退 | R | 右肩键 |
| 菜单移动、确认、返回 | 方向键、Enter、Backspace | 方向键、确认键、返回键 |
| 存档写保护 | Delete | 西侧面键 |

在电视上，一只 Switch Pro 手柄或一对左右 Joy-Con 各控制一名玩家。第一个操作手柄的人控制 1P。标题画面按 **−** 切换单双人，按 **＋** 进入选关，再按一次 **＋** 开战。按 **L** 打开系统菜单，菜单里按手柄上标的 **A** 确认、**B** 返回。

在电视系统中配对手柄后，进入 Settings → Controller Settings，同时按下同一只手柄的 L 和 R 可登记空闲玩家位。成对 Joy-Con 分别按左侧 L 和右侧 R。松开两个肩键后再使用菜单和回退。Web 的两个键盘玩家位始终可用。

切到后台或对战中手柄断开会暂停游戏。回到前台、接好手柄并松开按键后，Web 按 Enter 恢复。电视上由断开的玩家按下并松开 Start（＋），仅切换后台时由 1P 操作。游戏内手动暂停状态会保留。

System Menu 提供四个横排存档槽。左右选择槽位，已用槽位显示日期和画面预览，覆盖时可取消。Web 在同一浏览器和站点下保留存档，Android TV 存在应用私有目录。在 Settings 里打开 Screen Settings，可以选择 4:3、Zoom、Dot-by-Dot 和 Full Screen，也可切换抗锯齿与扫描线。

[2.1.0 图案核对](runtime/cartridge/artwork.md)记录坦克、道具和桌面标识的实测结果。

## 构建与验证

两端的工具链、手柄和键盘设置、存档与回退见[运行说明](runtime/README.md)。卡带回归覆盖 35 关、双人、连续两轮和结局事件。[卡带验收](runtime/cartridge/README.md) · [Switch 对照证据](runtime/cartridge/switch-comparison.md)

## 许可

[项目许可](LICENSE) · [第三方声明](THIRD_PARTY_NOTICES.md)
