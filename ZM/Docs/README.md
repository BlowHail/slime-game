# Slime Knight · 工程说明

[返回首页](../../README.md) · [技术档案](../../slime-dev/README.md)

## 工程入口

项目保留内部代号 `ZM`。使用 UE 5.8.4、Win64 和 DX12 / SM6 验证。首次打开前请编译 C++ 模块。编辑器默认地图为 `/Game/Slime/Maps/LVL_SlimeTest`。

| 用途 | 入口 |
|---|---|
| 玩家与体积参数 | `/Game/ZM/Characters/Slime/BP_SlimePlayer` → `SlimeVolumeControl` |
| 输入 | `/Game/ZM/Core/Input/IMC_Player` 和 [ZMPlayerController](../Source/ZM/ZMPlayerController.cpp) |
| 游戏框架 | `/Game/ZM/Core/Framework` 下的 GI_ZM、GM_SlimeTest、PC_ZM |
| 通行组件 | [SlimePassage.h](../Source/ZM/SlimePassage.h) 与 [SlimePassage.cpp](../Source/ZM/SlimePassage.cpp) |
| 通行测试 | `/Game/ZM/Maps/Tests/LVL_SlimePassage` |
| 化滩与操控骨架 | [V0.9.1 化滩滑行与操控骨架](08_V0.9.1_化滩滑行与操控骨架.md) |
| 拍击与飞溅 | [V0.9.2 流体伪足拍击与特效](09_V0.9.2_流体伪足拍击与特效.md) |
| 序章试玩与当前操控 | [V0.9.3 基础操作与白盒修复](10_V0.9.3_基础操作与白盒修复.md) |
| 序章场景、资产与外墙复测 | [V0.9.4 序章场景与碰撞](11_V0.9.4_序章场景与碰撞.md) |
| 序章地面与跟随镜头 | [V0.9.5 地面置换与镜头](12_V0.9.5_地面置换与镜头.md) |
| 序章镜头参数与轨迹对比 | [V0.9.6 镜头稳定性](13_V0.9.6_序章镜头稳定性.md) |
| 序章停步缓动与回中 | [V0.9.7 序章停步与回中](14_V0.9.7_序章停步与回中.md) |
| 龙血池、交互地雾与调参 | [V0.9.8 – V0.9.10 龙血沸腾与地雾涡旋](15_V0.9.8_龙血沸腾与交互地雾.md) |

## 摆放通道

将 `/Game/ZM/Rooms/BP_SlimePassage` 放在同一水平面上的开口中央，使原点与地面齐平。只调偏航角，保持单位缩放。在 PassageComponent 选择洞口、栅栏或特殊地缝，按需要调整宽度、长度和穿越速度。两端都要留出角色站立的空间。

角色需要落地、体积大于零且朝入口移动。序章矿道勾选了 `bRequirePuddle`，需要按 Shift 化滩。按住穿栅后继续滑行，松开后恢复。测试图仍可直接走过。进入前会检查出口空间与地面支撑。通行过程中暂时收窄碰撞半径，出口安全时恢复。当前依赖显式摆放的通道，普通墙面缝隙不会自动触发。

## 目录约定

关卡归 `Maps`，环境美术归 `Scene`，房间规则归 `Rooms`。流体模拟与材料继续使用 `/Game/Slime` 路径。

工程早期基于 Stack O Bot 搭建。公开版本使用独立角色和控制器，输入动作与映射上下文在 `/Game/ZM/Core/Input` 中配置（含移动、视角、跳跃、暂停、化滩、拍击、回流）。发布内容不包含原模板包、平台图标、引擎安装文件或预编译程序。DX11 / SM5 的 Niagara 编译仍有已知问题，请使用 DX12 / SM6。
