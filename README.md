# Box3DPhysics

> An **unofficial, not for BP, just-for-fun** Unreal Engine plugin that integrates Erin Catto's
> [Box3D](https://github.com/erincatto/box3d) physics engine, and mirrors the same
> demo scenes with UE's built-in **Chaos** so the two can be compared side by side.
>
> 这不是一个严肃的项目，并没有提供蓝图API调用Box3D：主要目的是对比 box3d 与 Chaos 在大规模刚体场景
> 下的基本性能差异，顺便把玩 box3d 的官方 sample。不要用于生产。


## Test Results / 测试结果

📹 [演示视频（Bilibili）](https://www.bilibili.com/video/BV12jKs6FE5Z)

测试场景为两张对比地图各测一遍（见 `Content/Maps/`）：**Dominoes**（30 圈约 5400 块骨牌连锁倒伏）和 **Washer**（40 块 hull 复合滚筒搅动 8000 个盒子）。两侧场景的布局、质量、摩擦、渲染管线逐项对齐。

| 场景（Game 线程帧耗时） | Box3D | Chaos | 倍数 |
|---|---|---|---|
| Dominoes | 7–8 ms | 14–16 ms | ~2× |
| Washer | 16–18 ms | 50–60 ms | ~3× |

| Chaos · Washer (50–60ms) | Box3D · Washer (16–18ms) |
|---|---|
| ![Chaos Washer](docs/assets/webp/README_image.webp) | ![Box3D Washer](docs/assets/webp/README_image-1.webp) |

| Chaos · Dominoes (14–16ms) | Box3D · Dominoes (7–8ms) |
|---|---|
| ![Chaos Dominoes](docs/assets/webp/README_image-2.webp) | ![Box3D Dominoes](docs/assets/webp/README_image-3.webp) |

> ⚠️ **公平性声明**：本对比不保证绝对公平，只求表现上尽量一致。已知差异见下文
> 「对比测试注意」——坐标换算、步长策略、同步路径、接触边距机制等均未严格拉平。
> 结论请理解为"开箱配置下的大致体感差距"，而非严格的求解器 benchmark。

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
- **渲染**：滚筒无现成引擎 mesh，用 `UProceduralMeshComponent` 按同一份板片顶点生成
  （每块板 6 面 × **双面**——每个 quad 以相反绕序 + 相反法线各发一份，UE 单面剔除下
  里外都可见；修掉了单绕序时"只从内部可见"的法线反向问题），每 tick
  `SetWorldTransform` 同步那一个 kinematic body——40 块板只同步一次；8000 内容盒走
  现有 ISM box bucket。滚筒材质为运行时构建的单色 lit 材质（常量 BaseColor +
  Roughness 0.35，模式同 `MakeStateColorMaterial` 但不用 custom data），颜色走
  actor 的 `WasherColor` 属性（默认蓝 `FColor(30,100,255)`）。几何/视觉/材质在
  `WasherMeshBuilder.h` 共享，box3d 与 Chaos 两侧的滚筒逐顶点一致。
- **API**：`UBox3DWorldSubsystem::SpawnKinematicHullCompound`（kinematic 复合 hull
  body，无 ISM 实例）+ `GetInstanceTransform`。
- **Chaos 镜像**（`AChaosSampleActor` Sample = Washer）：同一个滚筒、同 8000 盒
  （密度 1000 kg/m³ 对齐），差异点——
  - 碰撞板：Chaos 侧用 40 个带 `Center`+`Rotation` 的 `FKBoxElem` 拟合板
    （`SpawnCompoundBoxEx`），box3d 侧是 8 顶点 hull 梯形板；板片在 r1..r2 跨度上的
    梯形收窄 < 板宽的 5%，且有 10% 角重叠兜底，等价性足够。
  - 驱动：**box3d kinematic body 按速度积分，Chaos kinematic body 只跟随
    kinematic target**——Chaos 侧由 actor 每 tick 推进角度（-25°/s 绕 UE +Y）+
    同款漂移并 `SetKinematicTargetTransform`，视觉上两侧同速。
  - Chaos 侧 margin 走 actor 的 `CollisionMarginFraction`（当前默认 0.2 = 2cm，
    与 box3d speculative 触及距离对齐的那次修复）。
- **这个场景说明什么**：非凸容器不是只有 triangle mesh 一条路——box3d 的惯例是
  **凸 hull 组合（compound）**，凸-凸碰撞比 mesh 快且稳；kinematic 驱动 + 8000 动态体
  持续翻滚接触正是 `GetWasherCapacity` 标注 60000 contact 的压测点，检验的是 solver
  在持续大量接触下的吞吐，而非堆叠静止场景。


## Gyroscopic Torque（贾尼别科夫效应对比）

- **物理背景**：自由旋转的刚体绕最大/最小惯量轴稳定，绕**中间惯量轴**不稳定——
  微小扰动会周期性放大成 180° 翻转（网球拍定理 / Dzhanibekov effect）。这个场景
  对比的是两侧 solver 的**旋转积分保真度**，惯性张量的真实性是效应核心。
- **构造（照搬官方 `sample_bodies.cpp` GyroscopicTorque）**：失重（box3d
  `gravityScale=0` / Chaos `bDisableGravity`）动态复合体——32 边形圆柱杆
  （半径 0.15m、长 0.6m，从原点沿局部竖轴）+ 平板盒（b3 半长 1.0×0.05×0.1m），
  `updateBodyMass=false` 后统一 `ApplyMassFromShapes`（Chaos 侧走
  `CalculateMassPropertiesFromShapeCollection`）。初始角速度 b3 世界系
  (0.01, 0.01, 10) rad/s——UE 世界系 (-0.01, -10, -0.01) rad/s（赝矢量过反射映射
  带负号），box3d 侧经选项换算，Chaos 侧 `SetW` 直写。
- **惯量验证**（解析值，密度 1000）：总质量 82.41kg（杆 42.41 + 盒 40），COM 偏
  15.4cm；绕 COM 主惯量 I₁=3.53 < I₂=13.94 < I₃=16.73 kg·m²，体轴分解后角速度
  主要绕**中间轴**（I₂）→ 翻转应发生。Chaos 侧 spawn Verbose 日志输出实测
  `mass/com/I=(x,y,z)` 可对照。
- **渲染**：杆走 cylinder/capsule bucket（VisualOffset z+30cm），板走 box bucket，
  两个 ISM 实例挂在同一个 body 上（subsystem 新增 compound extra-visuals 同步）。
  两侧 Tick 各画一条黄色角速度箭头（`DrawDebugDirectionalArrow`），翻转瞬间可见
  箭头周期性反向。
- **零耗散要求**：贾尼别科夫效应要求角动量守恒——GyroscopicTorque 场景 spawn 时
  强制 `LinearDamping=0 / AngularDamping=0`（场景内覆盖，不改共享默认），否则
  Chaos 侧共享默认（0.01/0.05）会像空气阻力一样把旋转耗尽（实测箭头归零、不翻转
  的根因之一）。gyro body 另设 `bNeverSleep`。
- **Chaos 回转项必须显式开启（实测不翻转的根因之二）**：5.6 的积分器**支持**
  回转力矩（`PBDRigidsEvolutionGBF.cpp` → `Utilities::GetAngularVelocityAdjustedForGyroscopicTorques`），
  但是**逐 body 可选开关，默认关闭**（`FRigidParticleControlFlags` 零初始化）——
  不开它，惯量张量再准也不会翻转。本场景经 `FChaosSpawnOptions::bGyroscopicTorque`
  → `SetGyroscopicTorqueEnabled(true)` 开启。box3d 侧积分器原生含回转项，无需开关。
- **可视化**：黄箭头 = 角速度 ω（世界系，画锥进动、周期性反向）；绿箭头 =
  角动量 L = R·I·Rᵀ·ω（世界系，**必须恒定不动**——守恒量）。两侧单位统一
  kg·cm²/s（box3d 侧 ×10⁴ 换算）。L 漂移即 solver 角动量不守恒的直接证据。
- **诊断日志**：gyro spawn 的 mass/com/I 实测值用 **Display** 级别输出
  （`[Box3DSample] compound ...` / `[ChaosSample] gyro ...`，两侧各一条；其他
  spawn 日志保持 Verbose 不刷屏）。
- **观察点**：翻转是否发生、翻转周期两侧是否接近、长时间（分钟级）是否发散/进动
  漂移。注意：翻转周期对扰动项（0.01）和积分细节敏感，两侧周期不必逐次对齐，
  定性行为（周期性符号反转、角速度矢量画锥）一致即算通过。
- **测试**：`ABox3DSampleActor` / `AChaosSampleActor` Sample 选 **GyroscopicTorque**，
  并排摆放（间距几米即可，无地面交互），PIE 看箭头与杆的翻转节奏。

## 已知限制

- 仅 Win64 编辑器环境验证过；打包构建未测试（状态着色材质是编辑器下运行时
  构建，打包会回退默认材质）。
- 关节只接了 spherical / revolute / filter（wheel/prismatic 未接）。
- 不能销毁已 spawn 的 body（instance 不回收）。
- 更新 box3d 版本需重新同步 `Source/Box3DPhysics/Private/box3d` 下的源码拷贝。

## License

本插件代码 MIT。box3d 本身 © Erin Catto, MIT（见 `ThirdParty/box3d`）。
