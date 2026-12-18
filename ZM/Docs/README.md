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

## 摆放通道

将 `/Game/ZM/Rooms/BP_SlimePassage` 放在同一水平面上的开口中央，使原点与地面齐平。只调偏航角，保持单位缩放。在 PassageComponent 选择洞口、栅栏或特殊地缝，按需要调整宽度、长度和穿越速度。两端都要留出角色站立的空间。

角色需要落地、体积大于零且朝入口移动。进入前会检查出口空间与地面支撑。通行过程中暂时收窄碰撞半径，出口安全时恢复。当前依赖显式摆放的通道，普通墙面缝隙不会自动触发。

## 目录约定

关卡归 `Maps`，环境美术归 `Scene`，房间规则归 `Rooms`。流体模拟与材料继续使用 `/Game/Slime` 路径。

工程早期基于 Stack O Bot 搭建。公开版本使用独立角色和控制器，四个输入动作与映射上下文在新建资产中配置。发布内容不包含原模板包、平台图标、引擎安装文件或预编译程序。DX11 / SM5 的 Niagara 编译仍有已知问题，请使用 DX12 / SM6。
