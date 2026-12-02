# 架构说明

## 语言选择

本项目不适合把所有代码重写成同一种语言。

- 注入后端继续使用 C++23：目标游戏是 32 位程序，功能依赖 YRpp 类布局、
  `__fastcall`、裸函数、MSVC x86 内联汇编和固定机器码。改用 Rust 仍然需要
  大量 `unsafe`、FFI 和单独汇编桩，风险不会减少。
- 桌面壳使用 Rust/Tauri：适合处理本地配置、窗口、快捷键和日志。
- 页面使用原生 JavaScript：当前只有十一个开关和一个阵营选择器，不需要引入
  框架和 Node 运行时。
- PowerShell 负责 Windows 构建与部署，Python 只负责首次准备第三方依赖。

## 进程结构

```mermaid
flowchart LR
  A["Ares / Syringe"] --> B["C++ DLL"]
  B --> C["Trainer 状态协调器"]
  C --> D["十一个开关与实验性控制"]
  D --> E["MemoryAPI"]
  E --> F["gamemd.exe 已验证地址"]
  B --> G["127.0.0.1 WebSocket"]
  H["Tauri 桌面客户端"] --> G
  H --> I["原生 JavaScript UI"]
```

DLL 只能在游戏主线程安装功能 hook 或访问 YRpp 游戏对象。WebSocket 线程收到
事件后，通过 `TaskQueue` 投递回游戏主线程。客户端只连接回环地址，不向局域网
暴露内存修改接口。

## C++ 后端

`src/backend/hook/trainer.*` 只做三件事：

1. 把协议 ID 路由到对应功能；
2. 保存并广播实际开关状态；
3. 在每次游戏更新中调用需要轮询的功能。

具体实现分别位于：

- `build_anywhere.*`：只解除基地邻接/建造距离，保留原生地形检查；
- `aircraft_recall.*`：为全部在场敌军飞机排入原生部署目标事件；
- `force_input.*`：本地运行时输入锁；
- `garrisoned_building_repair.*`：驻军中立建筑的本地维修资格；
- `hidden_unit_display.*`：载具具体绘制路径中的隐身放行、Ground 层结束后的
  完全隐藏步兵补画、地下图层只读补画，以及 Ares 绘制类型返回点的伪装载具
  原型修正；
- `house_control.*`：保存本局原阵营并实验性切换本机 `CurrentPlayer`；
- `local_shroud.*`：迷雾绘制、黑幕点击/攻击、目标拾取和特殊移动权限；
- `map_boundary.*`：本地镜头矩形；
- `select_all_units.*`：仅覆盖本地选择 UI 中 FootClass 的不可选状态，建筑保持原生；
- `technology_unlock.*`：静态阵营名单（含焚风三个子阵营高科技挂件）、当前
  地图显式 `Owner=` 类型与选中单位科技来源；
- `unit_proxy_control.*`：不切换 `CurrentPlayer` 的跨阵营选择与原生命令发送者
  代理。

每个多点功能必须保证全开或全关。失败时恢复进入操作前的状态，不能留下半套
hook。

`hook_point.h` 是目标 EXE ABI 的唯一目录。`MemoryAPI` 在写入前验证原始字节，
并保存原始内容供关闭功能或卸载 DLL 时恢复。

## 桌面客户端

Rust 目录职责：

- `config.rs`：静态端口/快捷键配置和窗口尺寸文件；
- `hotkeys.rs`：注册 Alt 快捷键并转为 Tauri 事件；
- `window.rs`：窗口尺寸恢复与防抖保存；
- `lib.rs`：应用装配与唯一命令 `get_ws_port`。

JavaScript 目录职责：

- `feature_catalog.js`：界面可见功能、协议 ID 和默认状态；
- `backend_session.js`：重连、预选、实际状态同步；
- `main.js`：DOM 渲染和用户事件。

后端和前端仍需各自编译协议常量，因此
`scripts/check_source_contracts.ps1` 会检查 ID 与默认状态完全一致。

## 安全边界

“联机可用”在这里指修改仅影响本机呈现、输入或本地侧边栏，不代表绕过游戏的
同步机制。禁止新增会改变地图格、阵营发现、寻路、单位属性、经济或战役动作的
实现；也禁止为了本地 UI 效果改写运行时单位/建筑类型定义。详细机器码证据见
`MENTAL_OMEGA.md`。

`house_control.*` 是一个明确例外。它只改本机 `HouseClass::CurrentPlayer`
指针，让原生输入路径尝试以目标阵营生成网络事件；不改 `Owner`、
`IsHumanPlayer`、`IsInPlayerControl`、任务或生产状态。该行为可能被远端拒绝、
被 AI 覆盖或触发不同步，因此界面始终显示高风险警告，且不称为联机安全功能。

`unit_proxy_control.*` 不写 `CurrentPlayer`、`Owner`、
任务、生命值、生产或 AI 状态，只在已验证的对象选择/动作调用点放宽本机判定，
并把这些对象产生的原生战场事件发送阵营替换为源对象 `Owner->ArrayIndex`。
除通用 `TechnoClass` 调用点外，载具自身
`UnitClass::MouseOverObject/MouseOverCell` 的控制权门也必须成组代理，否则
地面移动会在到达通用判定与 MegaMission 构造前返回 `Action::None`。
每次下令重新验证对象、Owner 及当前 `HouseClass::Array`；不代理侧栏经济操作。
当前目标组合的该命令路径已经验证稳定；AI 仍可能随后覆盖命令。

`aircraft_recall.*` 复用同一发送阵营原则，但不修改选择。按钮事件在游戏线程
枚举 `AircraftClass::Array`，排除本机控制、盟军、中立、已销毁、Limbo 和
离图对象，再以飞机 Owner 的 `ArrayIndex`、目标 ID/RTTI 构造原生
`EventType::DEPLOY`。若 `EventClass::OutList` 已满，返回实际排入数量，不直接
修改飞机任务、乘员或 locomotor。

`garrisoned_building_repair.*` 不写建筑 `Owner`、驻军、生命值、维修状态或
经济数据。它只替换 `DisplayClass::DecideAction` 维修模式中的一次所有权读取；
符合“中立建筑且含 CurrentPlayer 驻军”时，后续仍由原生可维修性检查和
`EventType::REPAIR` 的生成、广播、执行路径处理。

阵营科技在加载当前场景时可只读打开地图 INI：只有地图段显式包含 `Owner=`
的运行时 `TechnoType` 才进入候选，再以游戏已合并的 `GetOwners()` 位掩码和
当前 `SideIndex` 匹配。实现不得改写类型的 Owner 掩码；地图临时 ID 必须与
静态阵营 ID 分开保存，并在场景卸载或身份变化时清除后重新枚举。

科技权限对生产事件中的工厂搜索仅在 `SessionClass::IsSingleplayer()` 为真时
放行；LAN/Internet 不得绕过该同步检查。科技树复查在原生删除入口保护已解锁
类型的原有 cameo；复查事件结束后只补充确实缺少的条目，禁止定时轮询、重建
已有条目、访问 `BuildType::CurrentFactory` 或改变 `FactoryClass`。取消解锁时
可以只读查询 `FactoryClass::CountTotal`：存在原生
生产队列的 ID 进入退役集合，停止获得新建造权限，但在队列清空前仍保护原有
cameo；队列清空后才移除保护。生产队列与进度完全交给原生生产路径维护。
