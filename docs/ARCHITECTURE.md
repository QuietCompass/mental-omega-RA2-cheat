# 架构说明

## 语言选择

本项目不适合把所有代码重写成同一种语言。

- 注入后端继续使用 C++23：目标游戏是 32 位程序，功能依赖 YRpp 类布局、
  `__fastcall`、裸函数、MSVC x86 内联汇编和固定机器码。改用 Rust 仍然需要
  大量 `unsafe`、FFI 和单独汇编桩，风险不会减少。
- 桌面壳使用 Rust/Tauri：适合处理本地配置、窗口、快捷键和日志。
- 页面用原生 JavaScript 管理功能开关、阵营控制、三个只读视图及 WebSocket
  会话。Node 只用于开发、构建和测试，客户端运行不依赖它。
- PowerShell 负责 Windows 构建与部署，Python 只负责首次准备第三方依赖。

## 进程结构

```mermaid
flowchart LR
  A["Ares / Syringe"] --> B["C++ DLL"]
  B --> C["Trainer 状态协调器"]
  C --> D["十一个开关与实验性控制"]
  D --> E["MemoryAPI"]
  E --> F["gamemd.exe 已验证地址"]
  B --> K["游戏窗口输入与合成画面"]
  K --> C
  B -. 仅调试 .-> G["127.0.0.1 WebSocket"]
  G -->|TaskQueue| C
  C --> J["Inspection 按需采集"]
  J -->|只读快照| G
  H["Tauri 桌面客户端"] --> G
  H --> I["原生 JavaScript UI"]
```

DLL 只能在游戏主线程安装功能 hook 或访问 YRpp 游戏对象。WebSocket 线程收到
事件后，通过 `TaskQueue` 投递回游戏主线程。客户端只连接回环地址，不向局域网
暴露内存修改接口。

## C++ 后端

`src/backend/hook/trainer.*` 负责协调游戏线程上的功能和查询。

1. 把协议 ID 路由到对应功能；
2. 保存并广播实际开关状态；
3. 在每次游戏更新中调用需要轮询的功能，并观察当前对局身份；
4. 将只读请求交给 `Inspection::Read`，返回值快照。

具体实现分别位于：

- `build_anywhere.*` 在本地建筑预览和占地复核中解除距离和黑幕限制，保留地形与占用判断。
- `aircraft_recall.*`：为在场敌机及活动中的中立空降运输机排入原生目标事件；
- `force_input.*`：本地运行时输入锁；
- `garrisoned_building_repair.*`：驻军中立建筑的本地维修资格；
- 「隐身显示与交互」由 `HiddenUnitDisplay` 统一管理。Alt+H 一次启停六个绘制点和三个鼠标处理点，任何一步失败时按逆序回滚。绘制保留隐身载具、完全隐藏步兵、地下单位和伪装载具原型。`hidden_click.*` 提供鼠标回调，`ReadHiddenPreview` 提供本机详情，强制攻击只在一次点击内有效，沿用原生地面动作和逐单位检查。
- `house_control.*`：保存本局原阵营并实验性切换本机 `CurrentPlayer`；
- `local_shroud.*` 负责迷雾绘制、黑幕点击、目标拾取和支援技能选点。特殊移动在光标和本机地面点击复核中共用同一条件，不写类型移动权限。支援选点只处理 Ares 本机鼠标路径的黑幕查询和光标显示，保留原生目标校验与命令处理。
- `intent_lines.*` 在游戏线程筛选敌军并解析攻击和移动终点。攻城判断使用本局合并后的类型、当前等级的攻击槽位和部署形态，类型和效果缓存限于一次采样。跨帧仅保存坐标和线型。`intent_painter.cc` 在战场视口内绘制独立图层，原生感应建筑和游戏命令保持不变。
- `map_boundary.*`：本地镜头矩形；
- `select_all_units.*`：仅覆盖本地选择 UI 中 FootClass 的不可选状态及两个
  `Spawned` 选择门槛，直接判断当前运行时对象、不解析地图文件，建筑保持原生；
- `technology_unlock.*`：静态阵营名单（含焚风三个子阵营高科技挂件）、当前
  地图显式 `Owner=` 类型、选中单位和科技库列表来源；
- `unit_proxy_control.*`：不切换 `CurrentPlayer` 的跨阵营选择与原生命令发送者
  代理。

每个多点功能必须保证全开或全关。失败时恢复进入操作前的状态，不能留下半套
hook。

`hook_point.h` 是目标 EXE ABI 的唯一目录。`MemoryAPI` 在写入前验证原始字节，
并保存原始内容供关闭功能或卸载 DLL 时恢复。

## 桌面客户端（可选调试工具）

Rust 目录职责：

- `config.rs`：静态端口/快捷键配置和窗口尺寸文件；
- `hotkeys.rs`：注册功能快捷键和可关闭的呼出、快照快捷键；
- `window.rs`：按 DPI 和工作区恢复窗口，独立控制置顶和小窗，仅保存普通尺寸；
- `lib.rs`：应用装配与端口、版本等查询命令。

JavaScript 目录职责：

- `feature_catalog.js`：界面可见功能、协议 ID 和默认状态；
- `backend_session.js`：重连、预选、实际状态同步及只读消息分发；
- `inspection_session.js`：活动页面的请求调度、超时重试和过期回复过滤；
- `inspection_panels.js`：单位快照、科技筛选与对照、生产队列的渲染；
- `main.js`：DOM 渲染和用户事件。

后端和前端仍需各自编译协议常量，因此
`scripts/check_source_contracts.ps1` 会检查 ID 与默认状态完全一致。

## 按需读取协议（7.25.0）

`get_state` 返回的状态新增 `inspection_version: 1`。旧客户端可以忽略这个
字段，新客户端收到缺失或为零的版本时不发送查询。三个页面共享同一个
`inspect` 请求，不分配新的 `FnLabel`，也不把大表放进状态广播。

`src/protocol/inspection.h` 定义四种查询。以下每行是一条独立的 WebSocket 消息。

```jsonl
{"type":"inspect","serial":1,"view":"selection"}
{"type":"inspect","serial":2,"view":"catalog","refresh":true}
{"type":"inspect","serial":3,"view":"status","id":"ABRM"}
{"type":"inspect","serial":4,"view":"production"}
```

`serial` 为非零 32 位无符号整数。只有 `catalog` 可以指定 `refresh:true`，
只有 `status` 可以携带非空 `id`（最多 96 字节，不含 NUL）。未选中条目时，
`status` 可用空 ID 检查对局是否变化，不调用原生建造判定。非法请求直接丢弃。

1. WebSocket 线程校验参数，每个连接只保留最新的待取查询，断线清除。
   游戏线程处理完原有命令后取出请求，在锁外采集。游戏暂停时超时重试不会
   叠加多次全表查询。`Inspection` 根据 `view` 调用
   `live_inspection.*` 读取选择或生产，或调用 `tech_catalog.*` 读取类型目录
   或单个类型状态。`inspection_text.*` 负责有界文本转换和显示名称。
2. 游戏线程只交回数值、字符串和容器。大型目录用
   `shared_ptr<const TechCatalog>` 共享不可变快照。WebSocket 线程序列化
   `type: "inspection"`，仅回复请求连接。消息回显 `serial` 和 `view`，并包含
   `epoch`、`frame`、`map`、`owner` 和数据 `val`。对局未就绪时 `epoch` 为
   0，`val` 为 `null`，与已就绪但没有选中单位或没有生产任务的空列表区分。
3. 客户端一次只等待活动面板的一个请求，按序号、视图和当前选项过滤迟到
   回复。切换页面只保留固定的单位快照，断线清空全部面板。返回常用功能或
   文档隐藏时停止轮询；Ctrl + Alt + U 可在后台单次请求选中单位。收到
   回复后，单位和生产约 600 ms 后再次采集，科技库仅约每 1.2 秒查询当前
   ID 的状态。分类筛选、搜索和分页均在客户端完成。目录超时为 12 秒，其他
   查询为 4.5 秒。超时后若已有数据则标明为上次读取的结果，等待 2 秒重试。

### 对局身份与缓存

`Inspection::Observe` 在游戏更新及切换阵营时检查场景、当前玩家和类型表是否
就绪。身份由场景实例及文件名、玩家实例及其 `UniqueID`、`SideIndex` 组成。
全局类型表的存储标识或条目数量变化只重建目录，保留本局权限。地址只作整数标识，不能从
缓存恢复指针。身份变化或帧号回退会递增 `epoch` 并丢弃目录，覆盖同一地图
重开和恢复原阵营的情况。场景自身的 `UniqueID` 随对象创建而增加，不适合
用作缓存键。

首次请求目录或手动刷新时重新采集。游戏内的类型参数若原地改变且身份未变，
请手动刷新目录。单位、生产和单项科技状态均现查。客户端收到不同的 `epoch`
会清除旧显示和固定快照，若正在查看科技条目则重新请求整表。固定快照只暂停
单位详情的画面更新，仍会接收新数据并检查对局变化。

## 科技操作和悬浮窗（7.26.0）

场上数量独立于静态类型表，随 `catalog` 和 `status` 回复的顶层 `present`
一起更新。缺少该字段表示不支持，空对象表示场上没有有效类型。
`get_state` 新增 `tech_epoch` 和 `catalog_unlocks`。后者只列出通过科技库
添加的 ID。无有效 epoch 时不允许发送科技操作。示例：

```jsonl
{"type":"unlock_tech","serial":1,"epoch":3,"source":"selection","id":"","enabled":true}
{"type":"unlock_tech","serial":2,"epoch":3,"source":"catalog","id":"ABRM","enabled":true}
{"type":"unlock_tech","serial":3,"epoch":3,"source":"catalog","id":"ABRM","enabled":false}
```

命令独立于合并的只读请求。按连接校验生命周期，排队超过 4 秒拒绝执行。
通过 `unlock_tech_result` 私有回执返回序号、对局、来源、实际 ID、操作、
成功与否、原因、侧栏可见性和保留状态。成功后广播实际状态。客户端等待最多
5 秒，超时只发状态查询，不重放命令。所选解锁沿用 ID 35。ID 40 已停用，其他编号保持不变。

## 沿岸布阵（7.32.2）

`coast_plan.*` 依据地形、可达性和本局单位类型分配站位。单击从指定位置向两侧
展开，拖选沿水陆交界的边走到终点，合并重复位置前保留向水中突出的格子。
贴水突出格与水陆斜接处的缺口都计入第一排。前排优先安排地面载具，
再依次安排不可碾压步兵和普通步兵。第二排换位保留前排优先级，出站指令不重试。
`coast_deployment.*` 负责游戏线程上的鼠标投影、当前选区验证和一次性确认。
按下及预览不下令。释放后只为玩家本人选中的有效地面载具和步兵提交原生移动事件。
切换对局、丢失焦点和聊天会取消预览。站位标记与意图线共用一次战场表面锁定。

## 游戏内面板（7.30.0）

`game_overlay.*` 只在游戏线程绑定现有窗口，接收 Insert 和 Alt+字母。
仅面板显隐键使用前台按下沿补检，操作键不轮询。默认 `desktop_bridge = false`，
不创建 WebSocket 服务，不注册全局按键。快捷键表同时负责查找和显示。
实验性操作复用 7.24.5 协调器，预选阵营 ID 有效期 5 秒。生产事件仍保留原有联机校验。
输入只进入有限队列，在更新时由 `overlay_menu.*` 处理。面板复用游戏线程的
状态与科技命令，不需要 WebSocket 连接。只在绘制成功后接收菜单操作，
失焦、进入聊天或改变对局时收起。配置属于 `ra2_trainer_backend.toml`。

`overlay_canvas.*` 按当前合成表面的分辨率确定默认布局。2560 × 1600 下默认
1000 × 750，用户可拖动调整。`OverlayLayout` 统一计算逻辑坐标、行数、滚动条和
点击范围。GDI 按同一比例直接绘制目标尺寸的 RGB565/555 位图。移动时复用缓存，
内容、尺寸或颜色格式改变时重绘。折叠按钮和短时提示只绘制所需像素。

普通功能仍按原有 50 ms 周期更新。输入和拖动在游戏循环提供的间隙按 8 ms
最短间隔处理，一次最多消费 32 个输入，只为最终状态生成位图。详情和生产页的
采样间隔为 100 ms，科技库场上统计为 300 ms。实际间隔受游戏循环调度影响。
绘制回调先调用原生消息绘制，再向合成画面复制缓存。
没有额外 HWND、桌面抢焦点、输入模拟或游戏生产命令。

`game_overlay`、`overlay_key`、`selection_shortcut` 通过状态通知桌面端。
离线预选只发送一次，后续采用后端实际状态，避免覆盖游戏内操作。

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
枚举 `AircraftClass::Array`：敌机分支排除本机控制、盟军和中立；运输机分支
只额外接受运行时类型为 `Category::AirLift`，且 `HasPassengers` 或当前任务为
`ParadropApproach` / `ParadropOverfly` 的中立对象。两条分支都排除已销毁、
Limbo 和离图对象。事件使用飞机 Owner 的 `ArrayIndex`、目标 ID/RTTI；敌机
通常只构造 `EventType::DEPLOY`，活动空降运输机则预留两个发送队列槽位并依次
构造 `EventType::IDLE`、`EventType::DEPLOY`，由原生停止处理先清除既定航线。
队列容量不足时返回实际完整排入的飞机数量，不直接修改任务、乘员或 locomotor。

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
