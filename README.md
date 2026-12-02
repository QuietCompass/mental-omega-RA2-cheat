# Mental Omega Local Assist

这是基于
[AdjWang/RA2YurisRevengeTrainer](https://github.com/AdjWang/RA2YurisRevengeTrainer)
精简并适配 Mental Omega 3.3.6 的本地辅助工具。除明确标记的实验性控制功能外，
项目只保留针对本地交互的功能，不包含经济、无敌、瞬间建造、射程、速度等旧修改
功能。

项目只支持 `MENTAL_OMEGA.md` 中记录的英文 Yuri's Revenge 1.001、
Mental Omega 3.3.6、Ares 和注入表哈希组合。兼容性脚本验证失败时请勿加载
后端 DLL。

## 功能

每次启动游戏时默认开启：

- 随意建筑（解除基地邻接/距离限制，仍遵守地形）；
- 强制开启剧情输入（同时阻止剧情强制移动、切换和持续跟随镜头）；
- 本地隐藏迷雾（已合并黑幕交互、目标拾取、特殊移动及强制攻击）；
- 所有单位可选择（步兵、载具和飞机，包括战役运行时加载的类型；不覆盖建筑）。

每次启动游戏时默认关闭：

- 本地解除镜头边界；
- 解锁玩家所属阵营科技（含地图临时 `Owner=` 单位、焚风三组件、AI 战斗替身与渗透高科技）；
- 解锁所选单位建造权限；
- 锁定当前建造科技（防止侧栏刷新移除，取消时保留已有生产队列）；
- 驻军中立建筑可维修（只放宽维修模式的本地所有权判定，不改变建筑所属方）；
- 隐身/钻地/伪装单位显示（含完全隐身步兵和幻影坦克真实原型，测试）；
- 单位代理控制（不切换阵营，仅代理被选单位的原生战场命令）。

开关状态只属于当前游戏和客户端会话，不写入持久化配置。

7.23.2 的伪装绘制会在 Ares 完成部署、水面和自定义载具类型选择后，仅把当前
伪装类型恢复为真实类型，避免幻影坦克的树木 SHP 被错误送入 VXL 绘制器。
7.24.2 删除了误指向 `DrawVeterancyPips` 且会被 Phobos 绕过的步兵 hook，
改为在 Ground 层结束后仅补画 `VisualType::Hidden` 的存活步兵。
7.24.3 补齐载具自有的 `UnitClass::MouseOverCell/Object` 控制权调用点，
外阵营载具现在可进入原生移动动作并沿既有 Owner 事件发送链下令。
7.24.4 会扫描当前地图中明确含 `Owner=` 的运行时单位类型，并按游戏合并后的
所属方位掩码加入玩家对应阵营科技；换图时会清除这些临时 ID，避免串入下一局。
7.24.5 补齐焚风三个子阵营各自的高科技组件：纳米纤维织机、网络核心和
云端穿透者的扩展组件在启用阵营科技解锁后会同时出现。

“驻军中立建筑可维修”启用后，进入侧栏维修模式并点击由当前控制阵营步兵驻守
的中立建筑即可生成游戏原生 `REPAIR` 事件。修改器不会写入建筑 `Owner`；
撤出全部当前阵营驻军后，该建筑会立即恢复原版的不可维修判定。

桌面客户端另提供“实验性阵营控制”：从当前 `HouseClass` 列表选择阵营后，
仅在本机切换 `HouseClass::CurrentPlayer`，恢复按钮会切回本局最初阵营。
它不停止 AI、不修改单位所属方，也不保证联机同步；可能出现命令被覆盖、CRC
不同步或掉线。

“单位代理控制”保持当前阵营、侧栏、科技、生产、视野和雷达不变，允许
选择其他阵营仍存活的步兵、载具、飞机和武装建筑，并尝试用对象所属阵营编号
发送移动、攻击、停止、部署等原生命令。同一选择组只能来自一个阵营；它不代理
生产、维修、出售、建造放置或超级武器。当前 Mental Omega 目标组合已验证该
原生命令路径稳定；载具的对象与地面动作会额外通过其专用 `UnitClass` 判定，
因此不再标记为实验功能；AI 仍可能随后覆盖命令。

客户端另提供一次性“敌军飞机返航”按钮。后端从 `AircraftClass::Array` 筛选
当前阵营的非盟军、非中立、存活且仍在地图中的飞机，并用每架飞机真实 Owner
的 `ArrayIndex` 生成原生 `DEPLOY` 事件。战斗机通常返航，运输机可能按自身
原生逻辑就地空降；该按钮不要求先开启单位代理控制。

## 运行

把 Release 产物部署到游戏目录后：

1. 启动 `Mental Omega Local Assist.exe`；
2. 再启动 Mental Omega，或者在游戏已经运行时打开客户端；
3. 客户端会自动连接本机 `127.0.0.1:35271`。

发布目录只需要 DLL 和 TOML；桌面菜单是第三个独立产物：

- `ra2_trainer_backend.dll`；
- `ra2_trainer_backend.toml`；
- `Mental Omega Local Assist.exe`。

DLL 由 Mental Omega 已有的 Ares/Syringe 加载，不要加入原仓库的
`wsock32.dll`。项目已移除旧 HTTP/HTML 页面，35271 端口只提供本机
WebSocket。

## 构建

C++ 后端必须使用 MSVC Win32：

```powershell
cmake --preset windows-x86
cmake --build --preset release --parallel
```

桌面客户端：

```powershell
$env:RUSTUP_DIST_SERVER = 'https://rsproxy.cn'
$env:RUSTUP_UPDATE_ROOT = 'https://rsproxy.cn/rustup'
rustup toolchain install stable

cd .\src\frontend\desktop
$env:PATH = "$env:USERPROFILE\.cargo\bin;$env:PATH"
npx.cmd --yes '@tauri-apps/cli@2' build
```

一次完成后端、测试、兼容性检查和桌面客户端构建：

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass `
  -File .\scripts\build_release.ps1 `
  -GameDirectories 'D:\Games\Mental Omega', 'D:\Games\Mental Omega safe'
```

部署到两个 Mental Omega 测试目录：

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass `
  -File .\scripts\deploy_mental_omega.ps1 `
  -GameDirectories 'D:\Games\Mental Omega', 'D:\Games\Mental Omega safe'
```

省略 `-GameDirectories` 时，脚本会在当前用户的 Documents 目录下自动查找
`Mental Omega` 和 `Mental Omega safe`。发布产物不包含 Mental Omega、
Yuri's Revenge、Ares 或其他游戏文件。

如果游戏正在运行，部署脚本会暂存锁定的 DLL，并在进程释放文件后自动替换；
当前进程仍需重新启动才能加载新 DLL。

## 联机风险

阵营控制、单位代理控制、敌军飞机返航和驻军建筑维修会尝试生成或改变本机发出的
原生操作。AI 可能覆盖这些命令，其他客户端或服务器也可能拒绝它们；阵营控制
尤其可能造成 CRC 不同步或掉线。不要在无法接受中断或存档损失的对局中启用这些
功能。

## 来源与许可

本项目包含从
[AdjWang/RA2YurisRevengeTrainer](https://github.com/AdjWang/RA2YurisRevengeTrainer)
衍生的代码。上游仓库目前没有声明开源许可证，因此本仓库也不擅自为上游代码
授予 MIT、Apache-2.0 等许可。详细说明见 `NOTICE.md`；公开可见不代表自动
获得复制、再分发或商业使用许可。

## 开发资料

注入后端依赖 32 位 YRpp 内存布局、固定机器码、MSVC 调用约定、裸函数和 x86
内联汇编，因此保留 C++23；Rust 负责桌面壳，界面使用少量浏览器原生
JavaScript。

项目入口与约束见 [AGENTS.md](AGENTS.md)，架构见
[docs/ARCHITECTURE.md](docs/ARCHITECTURE.md)，构建与发布流程见
[docs/DEVELOPMENT.md](docs/DEVELOPMENT.md)，逆向证据和功能原理见
[MENTAL_OMEGA.md](MENTAL_OMEGA.md)。
