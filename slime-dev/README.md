# Slime Knight · 流体技术

[返回首页](../README.md) · [工程说明](../ZM/Docs/README.md)

## 从粒子到表面

1. [体积组件](../ZM/Source/ZM/SlimeVolumeComponent.cpp)在 8,000 个槽位中分配活跃粒子。默认激活 2,000 个，开发版体积调节范围为 0–4。
2. Niagara 系统 `/Game/Slime/Niagara/NS_Slime` 通过 Neighbor Grid 3D 查找邻居，使用 PBF 约束密度，使用 XSPH 平滑速度。
3. 粒子写入三维密度场。[渲染模块](../ZM/Source/ZMShaders/Private/SlimeFieldBlur.cpp)调度[模糊计算着色器](../ZM/Shaders/SlimeFieldBlur.usf)，表面材质沿视线步进，寻找等密度面。
4. 表面折射、吸收和反光表现透明胶体，地面湿痕、阴影和焦散帮助判断接触位置。

角色移动由 [ZMPlayerCharacter](../ZM/Source/ZM/ZMPlayerCharacter.cpp) 处理。普通移动使用固定胶囊。角色在起跳和落地时更新 Niagara 的 `User.Airborne`，主体与湿痕发射器据此改变表现。

## 如何阅读源码

- [着色器历史版本](02_着色器源码/) 按开发阶段保存独立的 HLSL / USF 文本。旧版本适合对照思路。
- [v0.8.5 表面与贴花](02_着色器源码/V0.8.5_HDR吹制水晶玻璃重构_20261215/) 对应 v0.9.0 沿用的光学版本。
- 实际运行使用 [Niagara 资产](../ZM/Content/Slime/Niagara/) 与工程着色器。历史文件包含旧试验，编辑时请按版本核对节点和参数。

F6 用于切换预览。F7 只采样 Niagara 调度，评估完整渲染开销还要计入模糊、材质和贴花。
