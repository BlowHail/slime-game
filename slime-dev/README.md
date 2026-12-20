# Slime Knight · 流体与渲染技术

[返回首页](../README.md) · [工程说明](../ZM/Docs/README.md) · [设计概要](../slime-game-design/README.md)

## 1. 史莱姆主角：从粒子到玻璃表面

1. **粒子池与状态驱动**：[SlimeVolumeComponent](../ZM/Source/ZM/SlimeVolumeComponent.cpp) 在 8,000 个槽位中管理活跃粒子（测试场默认 2,000，序章初始 800，开发版体积范围 `0–4`），并在化滩滑行与拍击期间平滑驱动拍扁及伪足形变参数。
2. **GPU 流体模拟**：Niagara 系统 `/Game/Slime/Niagara/NS_Slime` 通过 Neighbor Grid 3D 查找邻居，使用 PBF 约束密度与 XSPH 维持黏性；[NM_PredictSlime](02_着色器源码/V0.9.2_流体伪足拍击与特效_20261219/NM_PredictSlime_After.hlsl) 在拍击帧对前半部 3D 粒子施加蓄力与甩击位移。
3. **体素重建与平滑**：粒子写入三维密度场，由 [SlimeFieldBlur](../ZM/Source/ZMShaders/Private/SlimeFieldBlur.cpp) 调度 [SlimeFieldBlur.usf](../ZM/Shaders/SlimeFieldBlur.usf) 进行平滑，表面材质沿视线步进提取等密度面。
4. **光学与地面交互**：表面结合折射、反射与内部吸收表现吹制水晶玻璃质感；地面湿痕、接触阴影与焦散贴花辅助空间定位。角色移动由 [ZMPlayerCharacter](../ZM/Source/ZM/ZMPlayerCharacter.cpp) 控制，移动胶囊保持固定，与动态流体体积解耦。

## 2. 场景 GPU 特效（v0.9.8 – v0.9.12）

- **沸腾龙血池**：[DragonBloodPool](../ZM/Source/ZM/DragonBloodPool.cpp) 与 [DragonBloodPoolSim](../ZM/Source/ZMShaders/Private/DragonBloodPoolSim.cpp) 调度 [DragonBloodPoolSim.usf](../ZM/Shaders/DragonBloodPoolSim.usf)，在 GPU 上联合驱动 1,024 个 SPH 粒子、12 个错相沸腾喷口、弹道飞溅液滴与池岸动态火光。
- **交互式体积地雾**：[GroundMist](../ZM/Source/ZM/GroundMist.cpp) 与 [GroundMistSim](../ZM/Source/ZMShaders/Private/GroundMistSim.cpp) 调度 [GroundMist.usf](../ZM/Shaders/GroundMist.usf)，在水平网格上平流雾量与尾流速度，按角色帧间移动线段注入推力并在远处房间自动休眠。
- **战斗液浪特效**：[SlimeCombatVfxComponent](../ZM/Source/ZM/SlimeCombatVfxComponent.cpp) 自动同步角色当前 `GelColor` 与 `CoreGlowColor`，生成极坐标弧浪与实例化弹道液滴。

## 3. 如何阅读着色器归档

- [着色器历史版本](02_着色器源码/) 按阶段保存独立的 HLSL / USF 源码，便于回溯光学与流体约束的演进思路。
- [v0.8.5 表面与贴花](02_着色器源码/V0.8.5_HDR吹制水晶玻璃重构_20261215/) 对应当前沿用的光学版本；[v0.9.2 伪足拍击](02_着色器源码/V0.9.2_流体伪足拍击与特效_20261219/) 记录了拍击形变前后的 `NM_PredictSlime` 差异。
- 运行时以 [Niagara 资产](../ZM/Content/Slime/Niagara/) 与 [工程 Shaders](../ZM/Shaders/) 为准。

> 开发版本中按 `F6` 可切换渲染预览，`F7` 仅采样 Niagara 调度耗时；评估完整帧耗时需计入体素模糊、表面材质、贴花与场景流体特效。
