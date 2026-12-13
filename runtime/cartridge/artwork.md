# 2.1.0 图案核对

目标是英文 Switch 合集中的 Battle City。官方目录确认了作品，第一关截图和已归档的四向开火录像用于核对实际画面。完整角度与履带参考取自红白机 CHR，图块 SHA-256 为 `a5d5a10b0fbe9b1a8b8806a06af2634d25ed993b3659131d01acdf86de9c00e9`。原版反汇编只用于交叉核对，构建读取仓库里的像素数据。[任天堂目录](https://www.nintendo.com/en-gb/Games/Nintendo-Switch-download-software/NAMCO-MUSEUM-ARCHIVES-Volume-2-1800373.html) · [原版反汇编](https://github.com/cyneprepou4uk/NES-Games-Disassembly/tree/main/Battle%20City) · [Switch 炮口取样](../../tests/nes/fixtures/switch-shells/README.md)

| 对象 | 对照结果 |
| --- | --- |
| 玩家、敌车 | 从成品卡带读出两列精灵并应用实际翻转。四级玩家、四类敌车各有四个独立方向和两帧履带，64 个姿态的像素索引全部吻合。横向玩家按 Switch 录像中的炮口位置下移一行。 |
| 星星、头盔、时钟、坦克、手雷、铁锹 | 逐个按游戏效果编号检查成品卡带。六张 16×16 图共 1,536 个像素索引，与原版一致。 |
| 地形与 HUD | 更新了水面、树林、冰面、基地、敌车计数、残机和关卡旗。出生、爆炸、护盾、炮弹与字样有单独的画面基准。水面使用原版静态图块配合现有调色板动画。 |
| 桌面 | Android 和 Web 共用 160×160 透明底图标。电视横幅为 320×180 黑底，所有语言共用。两张图都将初级玩家朝上的第一帧按 9 倍绘制，117×117 的可见图案居中。 |

本项目通过 APK 直接安装。为避免电视桌面重复显示应用名，横幅省略文字，由桌面显示本地化名称。只显示横幅的桌面将只看到坦克。这一设计不符合 [Google Play 的 Android TV 横幅文字要求](https://developer.android.com/docs/quality-guidelines/tv-app-quality)。

比较基线为 GitHub Actions 运行 `47316306613` 的 ARMv7 包。64 个姿态分别解码 256 个像素，共 16,384 个样点。旧包共 7,015 个像素与参考不同，新包为 0 个。两位初始玩家朝四个方向开火，炮口中心与弹道偏差均为 0。逐姿态 CSV 与图案对照图随本地交付物提供。

384 项 OAM 回归覆盖玩家槽位、树林遮挡、护盾、边界和精灵槽耗尽，验证本版的绘制结果。Web 与电视使用同一份 MMC5 卡带。背景与精灵各占一个 8 KiB 图形区，两个 8×16 精灵组成一辆坦克。[像素数据](pixels.json) · [姿态回归](../../tests/nes/tank_poses.py)
