# 坦克大战 · Battle City

Web 与 Android TV 共用一套 C++17 游戏核心，支持单人、同机双人、35 张地图和 Construction 编辑器。Web 通过 WebAssembly 运行，电视直接运行 ARM 本地代码。

## 运行

- **Web** 打开 [bc.jiangc.org](https://bc.jiangc.org/)，使用键盘操作。
- **Android TV** 登录 GitHub，打开 [Actions](https://github.com/JC6/BattleCity/actions/workflows/pages.yml)，从最近一次成功的 master 构建中下载 `BattleCity.apk`，直接安装。电视需运行 Android 14 或更高版本，并支持 32 位 ARM 应用。

电视应用 ID 为 `org.jiangc.bc`，版本名见 [VERSION](VERSION)。系统语言为中文时显示「坦克大战」，其他语言显示 Battle City。APK 使用调试签名，覆盖安装需要签名相同。

Web 支持键盘双人。打开页面后自动播放开场动画，第一次按游戏键时启用声音。加载或标题滚动期间按 Enter 可跳过动画，菜单出现后再按 Enter 确认。

下载中断会自动重试。若出现加载失败提示，按 Enter 重试，或等待网络恢复。首次完整缓存后可以离线重开原网址。更新会在旧标签页全部关闭后生效。开发期间两端均使用 V3 存档标识，快照结构可能随构建改变，旧存档可能无法读取。

## 操作

| 操作 | Web 键盘 | Android TV 手柄 |
| --- | --- | --- |
| 移动 | 1P 用 WASD，2P 用方向键 | 各自手柄的方向键 |
| 射击或绘制 | 1P 用 J / K，2P 用 N / M | A / B |
| 选择模式、开始或暂停 | 右 Shift 切换模式，Enter 确认 | Select 切换模式，Start 确认 |
| 存档、读档和显示设置 | Esc | 左肩键 |
| 直接回退 | R | 右肩键 |
| 菜单移动、确认、返回 | 方向键、Enter、Backspace | 方向键、确认键、返回键 |
| 存档写保护 | Delete | Pro 手柄和 Joy-Con 用 Y，通用手柄用 X |

在电视上，一只 Switch Pro 手柄或一对左右 Joy-Con 各控制一名玩家。第一个操作手柄的人控制 1P。标题画面按 **−** 切换单双人，按 **＋** 进入选关，再按一次 **＋** 开战。按 **L** 打开系统菜单，菜单里按手柄上标的 **A** 确认、**B** 返回。

**地图编辑** 在标题页选 CONSTRUCTION。用 WASD 或手柄方向键移动，反复按 J / K 或 A / B 切换地形，按住绘制键移动可连续铺设。按 Enter 或 Start 返回时光标仍停在 CONSTRUCTION。按右 Shift 或 Select 一次选单人、两次选双人，再进入选关决定难度。

开战时会保留基地周围的地形并恢复老鹰。坦克出生时会清空所在格。捡到铲子后基地周围会换成钢墙，效果结束后变为默认砖墙。通关后进入下一张内置地图。

在标题画面断开 1P 后，剩余的有效手柄可接管 1P。对战中保留原有玩家位置。地图编辑器只需一只手柄。

在电视系统中配对手柄后，进入 Settings → Controller Settings，同时按下同一只手柄的 L 和 R 可登记空闲玩家位。成对 Joy-Con 分别按左侧 L 和右侧 R。松开两个肩键后再使用菜单和回退。Web 的两个键盘玩家位始终可用。

切到后台或对战中手柄断开会暂停游戏。回到前台、接好手柄并松开按键后，Web 按 Enter 恢复。电视上由断开的玩家按下并松开 Start（＋），仅切换后台时由 1P 操作。游戏内手动暂停状态会保留。

System Menu 提供四个横排存档槽。左右选择槽位，已用槽位显示日期和画面预览，覆盖时可取消。Web 在同一浏览器和站点下保留存档，Android TV 存在应用私有目录。如果其他标签页改动了当前槽位，Web 会刷新预览，需重新确认操作。

在 Settings → Screen Settings 中，可用打开菜单时的游戏画面预览 4:3、Zoom、Dot-by-Dot 和 Full Screen，也可切换抗锯齿与扫描线。浅蓝色边框标出已生效的模式，四角光标指向当前操作项。

## 构建与验证

在仓库根目录运行 `bash tools/build.sh test` 验证核心，用 `bash tools/build.sh web` 和 `bash tools/build.sh android` 分别打包。产物位于 `build/battlecity/<版本号>/`。在 Actions 的 Summary 查看验收结果。构建环境见[运行说明](runtime/README.md)，源文件核对方式和测试范围见[验收依据](tests/README.md)。

[项目许可](LICENSE) · [第三方声明](THIRD_PARTY_NOTICES.md)
