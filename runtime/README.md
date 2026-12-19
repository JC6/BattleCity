# 运行与验证

`core/game.h` 定义输入、逐帧更新、图像、音频和快照接口，`core/menu.h` 管理两端共用的菜单状态和布局。`core/assets.py` 将仓库中的地图、图案和声音数据编译为只读数组。Web 与电视都按每秒 39375000 / 655171 帧推进，显示刷新率与游戏时钟分开。

## 工具

- 公共构建需要 CMake 3.22 及以上、Ninja 和 Python 3.10 及以上。在仓库根目录运行命令。
- Web 与主机测试需要 C++17 编译器、支持 wasm32 的 Clang 和配套的 LLD。默认使用 PATH 中的 `clang++`，也可设置 `WASM_CLANG` 为编译器绝对路径。测试使用 Node.js 24。
- 电视需要 JDK 17、Gradle 9、Android SDK 34、Build Tools 36.0.0 和 NDK 28.2.13676358。设置 `ANDROID_HOME`，如 NDK 单独安装再设置 `ANDROID_NDK_HOME`。可以用 `GRADLE_BIN` 指定 Gradle 可执行文件。

## 本地构建

```sh
bash tools/build.sh test
bash tools/build.sh android
bash tools/build.sh web
unzip -oq build/battlecity/2.2.0/BattleCity-Web.zip -d build/site
python3 -m http.server 8975 --bind 127.0.0.1 --directory build/site
```

浏览器打开 [本机页面](http://127.0.0.1:8975/)。服务器可为 HTML、JS 与 `.bin` 开启 gzip 或 Brotli。建议每次重新验证 `index.html` 和 `offline.js`，按内容摘要命名的 `core/` 文件可长期缓存。HTTPS 或 localhost 支持离线缓存。存档保存在 IndexedDB 和电视应用私有目录中。存档按字段以小端序编码，包含音频状态、画面、输入边沿和校验值。回退使用最近 16 个一秒间隔的快照。

Android 端通过 JNI 调用同一核心，以 SurfaceView 显示、AAudio 播放。仅打包 `armeabi-v7a`，电视最低系统版本为 Android 14。手柄断开和失焦会停止对局。实机验收需检查两位玩家分别控制、断线恢复、肩键菜单、音画流畅度和电视端存读档。

## 自动检查

核心测试读取[固定记录](../tests/fixtures/README.md)。浏览器测试还需要 FFmpeg 和 Playwright。保持上述 HTTP 服务运行，在另一终端执行下面的命令。浏览器测试会自行启停本机服务来验证离线重开。

限速测试从导航开始计时，全程不按键。测试核对画布第一次绘制的像素与开场第 62 帧一致，并在浏览器有机会显示这帧后结束计时。加载中按 Enter 的测试单独核对完整标题菜单，确保不会自动进入选关。

```sh
npm ci --prefix web --ignore-scripts
web/node_modules/.bin/playwright install --with-deps chromium webkit
node web/smoke.cjs build/site build/chromium chromium
node web/smoke.cjs build/site build speed
node web/smoke.cjs build/site build/webkit webkit
node web/menu.cjs http://127.0.0.1:8975/ build/menus
python3 tests/menu.py build/menus
```

推送到 `master` 或在 `master` 手动运行 GitHub Actions 时，构建和检查全部通过后会自动发布到 [官网](https://bc.jiangc.org/)。面向 `master` 的拉取请求和其他分支的手动运行只执行构建和检查。普通分支推送不会触发此工作流。报告 `Acceptance.html` 记录本次实测值。
