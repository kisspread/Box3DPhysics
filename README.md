# Box3DPhysics

> An **unofficial, not for BP, just-for-fun** Unreal Engine plugin that integrates Erin Catto's
> [Box3D](https://github.com/erincatto/box3d) physics engine, and mirrors the same
> demo scenes with UE's built-in **Chaos** so the two can be compared side by side.
>
> 这不是一个严肃的项目，并没有提供蓝图API调用Box3D：主要目的是对比 box3d 与 Chaos 在大规模刚体场景
> 下的基本性能差异，顺便把玩 box3d 的官方 sample。不要用于生产。

[Test Result(Bilibili)](https://www.bilibili.com/video/BV12jKs6FE5Z)

## What it does / 功能

- **Box3D 集成**：box3d 源码静态编译进插件模块（C17，`/fp:precise` 保证跨平台
  确定性），`UBox3DWorldSubsystem` 持有 `b3WorldId`，固定步长 60Hz / 4 substeps
  驱动 `b3World_Step`，多线程走 box3d 内置调度。
- **ISM 渲染管线**：每种形状一个 `UInstancedStaticMeshComponent` bucket，只回写
  动过的 body（`b3World_GetBodyEvents` + `BatchUpdateInstancesTransforms`），
  实例按状态着色（灰=休眠，蓝→红=速度）。
- **官方 sample 复现**：BoxTower / Dominoes（~5400 body）/ Bridge（150 板弹簧桥）/
  BallAndChain / BulletStack（CCD）/ SensorVisit / CharacterPlayground /
  **Washer**（复合 hull 滚筒 + 8000 盒，见下）。
- **角色与交互**：运动学胶囊角色（移植官方 CharacterMover）、Ragdoll
  （移植 `shared/human.c`，14 骨骼 + spherical/revolute 关节限位）、
  可发射小球、软弹簧抓取拖拽（`ABox3DDemoPawn` + `ABox3DDemoGameMode`，开箱即玩）。
- **Chaos 镜像**：`AChaosSampleActor` / `UChaosSampleSubsystem` 复刻 BoxTower /
  Dominoes / BulletStack，布局、质量、摩擦与 box3d 侧逐项对齐，底层直连
  Chaos scene（无每 body Component 开销），用于公平对比。

## Requirements / 环境

- Unreal Engine 5.7（其他 5.x 未测试），Windows。
- box3d 作为 git submodule 引入（MIT license）。

```bash
git clone --recurse-submodules <this-repo>
# 或已有克隆：git submodule update --init
```

## Usage / 用法

1. 把本仓库放进任意 UE C++ 工程的 `Plugins/Box3DPhysics/` 目录。
2. 编译工程的 Editor target。
3. 关卡里摆放：
   - `Box3DSampleActor` — box3d 官方 sample 复现，Details 里选 `Sample`。
   - `ChaosSampleActor` — Chaos 镜像场景（同布局同参数）。
   - `Box3DRagdollActor` — 人形布娃娃。
   - World Settings → GameMode Override 选 `Box3DDemoGameMode` 即可游玩
     （WASD/跳/冲刺，Shift+左键发射，右键拖拽，Ctrl 显示光标）。

## 键位

| 键 | 功能 |
|---|---|
| WASD / Space / Shift / 鼠标 | 移动 / 跳 / 冲刺 / 视角 |
| Shift + 左键 | 发射小球（准星方向，CCD） |
| 右键按住 | 抓取拖动动态 body（软弹簧） |
| Ctrl 按住 | 显示光标 + hover 高亮 + 锁定镜头俯仰 |

## 对比测试注意

- Chaos 免坐标换算（主场优势）；box3d 固定 60Hz/4 substeps，Chaos 用项目默认
  步长；Chaos 侧目前每帧全量同步（box3d 侧只同步动过的 body）。
- Chaos 会撞关卡里其他碰撞体（box3d 世界是隔离的），对比时注意清场。
- 作者 Erin Catto 的建议（"不替代 Chaos 接口、Subsystem 持有 world、用内置
  scheduler"）与本插件架构一致。

## Washer（Benchmark/Washer 复刻）

- **碰撞构造（照搬官方 `shared/benchmarks.c` `CreateWasher`）**：滚筒是**一个
  `b3_kinematicBody` 挂 40 个 convex hull shape**——36 块环形墙板（半径 16..18m、
  深度 ±10m、每块 10°、边缘 10% 角重叠）+ 4 根径向辐条（半径 14..16m，每 90° 一根），
  每块都是 8 顶点 `b3CreateHull` 板。角速度 25°/s 绕筒轴（box3d +Z → UE Y，轴交换是
  反射变换，角速度作为赝矢量要额外取负号，见 `SpawnKinematicHullCompound`），
  另有官方同款微小漂移速度 (0.1, 0, -0.2) cm/s。内容物 20³=**8000 个动态盒**
  （半长 0.2m、间距 0.8m）堆在筒心。
- **渲染**：滚筒无现成引擎 mesh，用 `UProceduralMeshComponent` 按同一份 hull 顶点生成
  （每块板 6 面，法线按外朝自动翻面），每 tick `SetWorldTransform` 同步那一个
  kinematic body——40 块板只同步一次；8000 内容盒走现有 ISM box bucket。
- **API**：`UBox3DWorldSubsystem::SpawnKinematicHullCompound`（kinematic 复合 hull
  body，无 ISM 实例）+ `GetInstanceTransform`。
- **这个场景说明什么**：非凸容器不是只有 triangle mesh 一条路——box3d 的惯例是
  **凸 hull 组合（compound）**，凸-凸碰撞比 mesh 快且稳；kinematic 驱动 + 8000 动态体
  持续翻滚接触正是 `GetWasherCapacity` 标注 60000 contact 的压测点，检验的是 solver
  在持续大量接触下的吞吐，而非堆叠静止场景。
- **测试**：摆 `ABox3DSampleActor` → Sample 选 **Washer** → PIE。滚筒在 actor 上方
  21m 处旋转搅盒；开 `stat unit` 看 8000 body + 复合滚筒的帧耗。

## 已知限制

- 仅 Win64 编辑器环境验证过；打包构建未测试（状态着色材质是编辑器下运行时
  构建，打包会回退默认材质）。
- 关节只接了 spherical / revolute / filter（wheel/prismatic 未接）。
- 不能销毁已 spawn 的 body（instance 不回收）。
- 更新 box3d 版本需重新同步 `Source/Box3DPhysics/Private/box3d` 下的源码拷贝。

## License

本插件代码 MIT。box3d 本身 © Erin Catto, MIT（见 `ThirdParty/box3d`）。
