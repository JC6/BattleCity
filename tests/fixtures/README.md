# 回归记录

固定输入与参考输出从旧版本保留。测试仅仅读取这些文件。更新基准需要保留来源及独立测量结果。

- `catalogue.csv` 记录 35 关的地形、敌人顺序和分组。`switch-shells/tank-poses.csv` 保存 384 组方向、履带、等级和遮挡的图案摘要。
- `campaign/` 保存单人和双人的输入与状态。`stages/loop.*.gz` 覆盖连续两轮。状态对照包含角色、子弹、生命、分数、击毁、敌人余量、基地和地形。
- `frames/*.fnv.gz` 来自迁移前提交 `a729c66` 的 Web 画面。单人、双人按对应输入回放，演示不输入。各行从第 0 帧开始，对可见的 256 × 224 区域逐像素按低 24 位 RGB 值计算 32 位 FNV-1a。三段分别为 5,474、3,902、3,284 帧。
- `audio.csv` 和[五条结局](ending/platform-events.md)用于音效、混音与时序检查。帧号、事件顺序和值逐项比较，周期误差适用于音频寄存器写入。
- [菜单](switch-menu/README.md)、[炮口](switch-shells/README.md)和[结尾](switch-terminal/README.md)保留历史测量的出处。当前测试直接使用既有数据。
