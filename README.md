# Slime Knight

> **你吞下的一切，塑造了你。**

[![Unreal Engine 5.8.4](https://img.shields.io/badge/Unreal_Engine-5.8.4-111111?logo=unrealengine)](https://www.unrealengine.com/)
[![C++ / HLSL](https://img.shields.io/badge/C%2B%2B%20%7C%20HLSL-00599C?logo=cplusplus)](#技术亮点与架构)
[![v0.9.12](https://img.shields.io/badge/Version-v0.9.12-2563EB)](#开发进度)
[![In Development](https://img.shields.io/badge/Status-In_Development-EA580C)](#开发进度)

**Slime Knight** 是一款使用 Unreal Engine 5 开发的 3D 斜俯视角动作 Roguelite 独立游戏。  
一名死于矿难的矿工学徒在古龙的血液中重生成了一只透明史莱姆——你操控的不是固定网格，而是一团**实时 GPU 流体模拟**的活体胶质：身体的形态、体积与流动会直接参与移动、穿障、战斗与成长。

[实机预览](#实机预览) · [当前可玩内容](#当前可玩内容) · [技术亮点与架构](#技术亮点与架构) · [开发进度](#开发进度) · [快速开始](#快速开始) · [工程说明](ZM/Docs/README.md) · [技术档案](slime-dev/README.md) · [设计概要](slime-game-design/README.md)

---

## 实机预览

### 实时 GPU 流体与吹制水晶玻璃光学

![龙血琥珀史莱姆动态拉伸近景：折射、内部微气泡、接触阴影与焦散](slime-dev/images/slime_fluid_amber.png)

> *Niagara GPU（Neighbor Grid 3D + PBF / XSPH）与三维密度场 Ray Marching（[SlimeFieldBlur.usf](ZM/Shaders/SlimeFieldBlur.usf)）：实时形变拉伸、背景折射、内部微气泡与琥珀吸收焦散。*

### 龙骨厅交互式体积地雾

![龙骨厅交互式流体地雾：史莱姆滑行急停后冷雾翻卷、散开与回填](slime-dev/images/ground_mist_wake.webp)

> *序章龙骨厅实机（UE 5.8.4 · DX12 / SM6）：史莱姆穿过冷白体积地雾并急停时，自定义 Compute Shader（[GroundMist.usf](ZM/Shaders/GroundMist.usf)）实时驱动尾流推力、涡旋翻卷与雾量回填。*

---

## 当前可玩内容

### 已实现原型（v0.9.12）

- **实时 GPU 流体主角**：8,000 粒子槽位（默认激活 2,000，开发版支持 `0–4` 动态调体积），具备折射、反射、内部吸收、接触阴影、焦散与地面湿痕。
- **化滩滑行与穿障**：按住 `Shift` 将身体拍扁高速滑行（短按保底冲刺 + 起步无敌帧，长按持续转向滑行），可穿过铁栅、洞口与地缝等特殊通道。
- **流体伪足三段拍击与回流骨架**：鼠标左键触发 **左→右横扫 / 右→左反手 / 广域重砸** 三段连招，本体 3D 流体粒子直接甩出伪足并伴随色系自适应液浪与弹道飞溅液滴；支持预输入缓冲与 `Shift` 取消；`E` 键触发向心回流脉冲。
- **序章五房间连贯动线**：`LVL_Prologue` 串联 **龙血池 → 铁栅矿道 → 晶虫窝 → 龙骨大厅 → 魔像大厅** 五张房间子图，配套斜俯视跟随镜头稳定性与停步回中调优。
- **GPU 场景流体特效**：
  - **沸腾龙血池**：基于 Compute Shader 的 SPH 粒子模拟、多喷口错相气泡鼓包、弹道飞沫与动态暖火光。
  - **交互式体积地雾**：每房间独立色调与密度，角色移动、滑行和落地均会在雾场中实时推开尾流与扩散波。

### 完整版核心玩法愿景

- **吞噬与成长**：吞噬敌人与残骸实时增大体积，直接拓展攻击半径与压迫感。
- **体内悬浮战利品**：吸收的晶核与战利品悬浮在半透明身体内部，让构筑成长肉眼可见。
- **半拟态战斗**：以黏液包裹装备残片形成不同攻击模组，围绕体积、湿痕与回流做资源博弈。
- **吞噬与叙事抉择**：面对拥有独立故事的角色，是否吞噬将影响后续剧情与王国真相。

---

## 技术亮点与架构

本项目重点探索 **UE5 自定义 Compute Shader + Niagara GPU 流体** 在实时动作游戏中的落地，核心管线全部以 C++ 与 HLSL 编写：

```text
Niagara GPU (Neighbor Grid 3D · PBF · XSPH · 3D 伪足形变)
        │
        ▼
3D 密度场体素 ──▶ SlimeFieldBlur.usf (RDG Compute Shader 平滑)
        │
        ▼
Ray Marching 等密度面 (折射 / 吸收 / 焦散 / 接触阴影 / 湿痕)
```

| 子系统 | 核心技术方案 | 源码入口 |
|---|---|---|
| **流体体积与粒子池** | 8,000 槽位动态激活、化滩拍扁平滑插值、伪足参数驱动 | [SlimeVolumeComponent.cpp](ZM/Source/ZM/SlimeVolumeComponent.cpp) |
| **流体表面平滑** | 自定义 `ZMShaders` 模块与 RDG Compute Shader 体素模糊 | [SlimeFieldBlur.cpp](ZM/Source/ZMShaders/Private/SlimeFieldBlur.cpp) · [SlimeFieldBlur.usf](ZM/Shaders/SlimeFieldBlur.usf) |
| **动作操控与镜头** | `ESlimeActionState` 状态机、三段连招与输入缓冲、滑行穿障、斜俯视镜头回中 | [ZMPlayerCharacter.cpp](ZM/Source/ZM/ZMPlayerCharacter.cpp) · [ZMPlayerController.cpp](ZM/Source/ZM/ZMPlayerController.cpp) · [SlimePassage.cpp](ZM/Source/ZM/SlimePassage.cpp) |
| **战斗液浪特效** | 自动同步主体配色的极坐标弧浪与实例化弹道液滴池 | [SlimeCombatVfxComponent.cpp](ZM/Source/ZM/SlimeCombatVfxComponent.cpp) |
| **沸腾龙血池** | 1,024 粒子 SPH + 12 错相沸腾喷口 + 128 弹道飞溅采样 + 动态火光 | [DragonBloodPool.cpp](ZM/Source/ZM/DragonBloodPool.cpp) · [DragonBloodPoolSim.usf](ZM/Shaders/DragonBloodPoolSim.usf) |
| **交互式体积地雾** | 2D 流场平流与尾流推力、帧间线段防穿模采样、视距休眠与体积步进 | [GroundMist.cpp](ZM/Source/ZM/GroundMist.cpp) · [GroundMist.usf](ZM/Shaders/GroundMist.usf) |

更多着色器演进记录与历史 HLSL 归档见 [技术档案](slime-dev/README.md)。

---

## 开发进度

| 阶段 | 主要内容 | 状态 |
|---|---|---|
| `v0.1 – v0.4` | Niagara GPU 粒子、Neighbor Grid 3D、PBF 密度约束与 XSPH 黏性 | ✅ 完成 |
| `v0.5 – v0.6` | 动态体积粒子池与 GPU 性能分析优化 | ✅ 完成 |
| `v0.7 – v0.8.5` | 三维体素密度场、Compute Shader 模糊与 HDR 吹制水晶玻璃光学 | ✅ 完成 |
| `v0.9.0` | 斜俯视操控与洞口/铁栅/地缝通道系统 | ✅ 完成 |
| `v0.9.1 – v0.9.3` | 化滩滑行、3D 流体伪足三段拍击、飞溅特效、回流骨架与基础操作回归 | ✅ 完成 |
| `v0.9.4 – v0.9.7` | 序章五房间搭建、外墙碰撞修复、地面置换与跟随镜头稳定性/停步回中 | ✅ 完成 |
| `v0.9.8 – v0.9.12` | GPU 沸腾龙血池、五房间交互式体积地雾与尾流柔化 | ✅ 完成 |

### 下一步计划

- [x] 化滩滑行与通道交互
- [x] 流体伪足三段拍击与飞溅特效
- [x] 序章五房间场景与 GPU 场景流体特效（龙血池 / 地雾）
- [ ] 敌人 AI、受击反馈与伤害结算
- [ ] 黏液湿痕与回流玩法实装
- [ ] 吞噬成长与体内晶核/战利品悬浮展示
- [ ] 半拟态装备战斗与 Roguelite 房间循环

---

## 快速开始

### 运行环境

- **引擎**：Unreal Engine 5.8.4（使用自编译引擎时需在本机重新关联 `.uproject`）
- **平台与渲染**：Windows 64 位 · **DirectX 12 / Shader Model 6**（DX11 / SM5 下 Niagara 编译存在已知问题）
- **编译工具**：Visual Studio C++ 游戏开发工作负载

### 编译与试玩

1. 克隆仓库并右键 `ZM/ZM.uproject` 关联本机 Unreal Engine，生成 Visual Studio 工程文件。
2. 以 `Development Editor / Win64` 配置编译 `ZMEditor` 目标。
3. 打开 `ZM/ZM.uproject`，可在以下三张地图中直接点击 **Play** 体验：
   - `/Game/ZM/Maps/Game/LVL_Prologue`：序章五房间实机体验（化滩穿铁栅、龙血池、交互地雾）
   - `/Game/Slime/Maps/LVL_SlimeTest`：默认流体测试场（自由观察体积调节、三段拍击与光学表现）
   - `/Game/ZM/Maps/Tests/LVL_SlimePassage`：洞口、栅栏与地缝通道专项测试场

> **关于第三方场景资源**：公开仓库仅包含自研源码、着色器与自制核心资产；本机用于序章装饰的第三方 Fab / Megascans 资产包因许可与体积限制已排除在版本库之外。

### 操作说明

| 操作 | 键鼠 | 手柄 | 说明 |
|---|---|---|---|
| 移动 | `W A S D` | 左摇杆 | 沿斜俯视屏幕方向移动 |
| 跳跃 | `Space` | `A` / 下键 | 原地或移动中跳跃，落地可推开地雾 |
| 化滩滑行 | `Shift` | `B` / 右键 | 短按冲刺（起步带无敌帧）；长按持续滑行并钻过铁栅 |
| 伪足拍击 | `鼠标左键` | `X` / 左键 | 朝光标方向三段连招（左扫 / 右扫 / 重砸），可被 `Shift` 取消 |
| 黏液回流 | `E` | `RB` | 触发向心液体回流脉冲（玩法挂载骨架） |
| 暂停 | `Esc` | — | 独立运行时暂停/恢复（编辑器内可能被接管） |

<details>
<summary>开发调试快捷键（非 Shipping 构建）</summary>

| 按键 | 功能 |
|---|---|
| `V` | 切换固定斜俯视角与自由视角 |
| `+` / `-` / `0` | 增减史莱姆体积（`0–4`） / 复位默认体积 `1.0` |
| `F3` | 显示或隐藏调试信息（含拍击范围与状态） |
| `F6` | 切换渲染预览 |
| `F7` | 采样 Niagara GPU 调度耗时 |

</details>

---

## 项目结构

```text
slime-game/
├── ZM/                         Unreal Engine 5 工程
│   ├── Source/
│   │   ├── ZM/                 玩法模块（角色、控制器、体积、通道、战斗特效、龙血池、地雾）
│   │   └── ZMShaders/          渲染模块（RDG Compute Shader 调度）
│   ├── Shaders/                自定义 HLSL / USF 着色器
│   ├── Content/                自制蓝图、材质、Niagara 与测试/序章关卡
│   ├── Config/                 默认工程配置
│   ├── Docs/                   工程说明与规范入口
│   └── ZM.uproject
├── slime-dev/                  流体技术档案、历史着色器源码与实机图
├── slime-game-design/          游戏设计概要
└── README.md
```

---

## 关于项目

**Slime Knight** 是一个持续推进中的个人独立游戏项目，旨在探索实时流体模拟在 3D 动作游戏中的手感、视觉与玩法融合。欢迎通过 [工程说明](ZM/Docs/README.md) 与 [技术档案](slime-dev/README.md) 了解更多实现细节。
