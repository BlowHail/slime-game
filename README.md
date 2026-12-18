# Slime Knight

> **你吞下的一切，塑造了你。**

Slime Knight 是一款使用 Unreal Engine 5 开发的 3D 斜俯视角动作 Roguelite 游戏。

一个死于矿难的矿工学徒，在古龙的血液中重生成了一只史莱姆。他想找回自己是谁，却逐渐发现，整个王国都建立在吞噬这条龙的基础上。

![Unreal Engine 5.8.4](https://img.shields.io/badge/Unreal_Engine-5.8.4-black?logo=unrealengine)
![C++](https://img.shields.io/badge/C%2B%2B-00599C?logo=cplusplus)
![v0.9.0](https://img.shields.io/badge/Version-v0.9.0-blue)
![开发中](https://img.shields.io/badge/Status-In_Development-orange)

[开始试玩](#启动工程) · [游戏设计概要](slime-game-design/README.md) · [技术档案](slime-dev/README.md) · [工程说明](ZM/Docs/README.md)

## 游戏预览

### 实时流体与环境交互

![移动中的史莱姆向后拉长，在地面留下逐渐消退的湿痕](slime-dev/images/trail.png)

### 斜俯视角与特殊地形通行

![斜俯视测试场，从左到右依次为洞口、栅栏和特殊地缝](slime-dev/images/passages.png)

*以上为开发阶段实机截图，场景采用原型测试资源。*

## 核心玩法设计

当前原型可以体验移动、跳跃、体积调节和特殊通道穿越。以下是完整游戏的设计方向。

- **吞噬与成长**　吞噬敌人和物品，让身体越变越大，扩大攻击范围。
- **流体形态**　身体随移动、跳跃和环境接触实时变形，在地面留下黏液轨迹。
- **体内战利品**　晶核与战利品悬浮在半透明的身体里，让每一次成长都看得见。
- **半拟态战斗**　用黏液包裹残骸与装备，组合出不同的战斗形态。
- **化滩与回流**　摊成黏液穿过战场，再将散落的身体召回。
- **吞噬与抉择**　面对拥有独立故事的角色，玩家的吞噬选择将影响后续剧情。

## 技术实现

| 技术模块 | 实现方案 |
|---|---|
| 流体模拟 | Niagara GPU Simulation |
| 粒子邻域搜索 | Neighbor Grid 3D |
| 流体约束 | Position Based Fluids（PBF） |
| 黏性模拟 | XSPH |
| 表面重建 | 三维密度场与 Ray Marching |
| 表面平滑 | 自定义 Compute Shader |
| 光学表现 | 折射、反射、吸收与焦散 |
| 动态体积 | 8,000 个粒子槽位，默认激活 2,000 个 |
| 地面交互 | 湿痕、接触阴影与焦散贴花 |
| 角色控制 | C++、Enhanced Input 与蓝图 |

## 开发进度

| 版本 | 开发内容 | 状态 |
|---|---|---|
| v0.1 | 基础粒子模拟 | ✅ 完成 |
| v0.2–v0.4 | 流体约束与形态控制 | ✅ 完成 |
| v0.5 | 动态体积与粒子池 | ✅ 完成 |
| v0.6 | GPU 性能分析与阶段性优化 | ✅ 完成 |
| v0.7 | 体素密度场与连续表面 | ✅ 完成 |
| v0.8 | 果冻材质与光学系统 | ✅ 完成 |
| v0.8.5 | HDR 水晶玻璃材质 | ✅ 完成 |
| v0.9.0 | 斜俯视操控与特殊地形通行 | ✅ 完成 |

### 后续计划

- [ ] 化滩与滑行
- [ ] 黏液湿痕玩法
- [ ] 黏液回流
- [ ] 吞噬与成长
- [ ] 体内晶核与战利品
- [ ] 分裂与回收
- [ ] 战斗系统
- [ ] 房间生成与 Roguelite 循环

## 项目结构

```text
slime-game/
├── ZM/                      Unreal Engine 工程
│   ├── Content/             游戏资产
│   ├── Source/              C++ 源码
│   ├── Shaders/             自定义着色器
│   ├── Config/              工程配置
│   ├── Docs/                工程说明
│   └── ZM.uproject
├── slime-game-design/       游戏设计概要
├── slime-dev/               流体技术档案、着色器与实机图
└── README.md
```

## 运行环境

| 项目 | 开发及验证环境 |
|---|---|
| 引擎 | Unreal Engine 5.8.4 |
| 平台 | Windows 64 位 |
| 图形接口 | DirectX 12 · Shader Model 6 |
| 开发语言 | C++ / HLSL / Blueprint |

## 启动工程

1. 安装匹配的 Unreal Engine 和 Visual Studio C++ 游戏开发工具链。
2. 克隆仓库。若使用自编译引擎，先将 `ZM/ZM.uproject` 关联到本机引擎。
3. 生成 Visual Studio 工程文件，以 `Development Editor / Win64` 配置编译 `ZMEditor`。
4. 打开 `ZM/ZM.uproject`。默认关卡 `LVL_SlimeTest` 用于观察流体效果。
5. 在内容浏览器中打开 `/Game/ZM/Maps/Tests/LVL_SlimePassage`，点击 **Play**。用 A、D 对齐通道，按住 W 进入，到另一侧后按 S 返回。

### 操作说明

| 按键 | 功能 |
|---|---|
| WASD | 按屏幕方向移动 |
| Space | 跳跃 |
| V | 切换斜俯视角与自由视角 |
| Esc | 独立游戏暂停或恢复，编辑器可能接管按键 |
| + / - | 调整体积 |
| 0 | 恢复默认体积 |
| F3 | 显示或隐藏调试信息 |
| F6 | 切换渲染预览 |
| F7 | 采样 Niagara GPU 调度耗时 |

视角切换、体积调节和调试快捷键供开发版本使用。

## 关于项目

Slime Knight 是一个持续开发中的个人独立游戏项目。项目希望探索实时流体模拟在动作游戏中的可能性，让角色的身体形态、体积变化与战斗机制相互影响。
