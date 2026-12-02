# Mental Omega 适配说明

## 固定环境

- 本地验证使用两个独立游戏副本；发布脚本默认在当前用户的 Documents 目录下
  查找 `Mental Omega` 和 `Mental Omega safe`，也可以通过 `-GameDirectories`
  显式指定其他路径。
- Mental Omega：3.3.6
- `gamemd.exe`：英文 Yuri's Revenge 1.001
- SHA-256：
  `7CD005D263FDE203D9C84548200A057A8DF61D724DA3C6BD1E521EEB61CD0747`
- `Ares.dll` SHA-256：
  `93CE890F387A6C1B3240A2DD7B674F25FEC5A0E96F0B0D0306796B2EDF7B5B83`
- `Ares.dll.inj` SHA-256：
  `8877F21A2E4DE10CB3612A4A97E801E057489B6A15D39BFD3706EA58C05ED5C4`
- 映像基址：`0x00400000`

修改器使用固定地址。`scripts/check_mental_omega_compatibility.ps1` 会同时验证
EXE、Ares 和注入表哈希、72 个功能修改点以及五个控制流出口/目标的原始字节，
并检查功能修改点是否与 `Ares.dll.inj` 重叠。检查失败时不应加载 DLL。

## 运行结构

1. Ares/Syringe 通过 DLL 中的 Syringe hook 段加载后端。
2. 后端挂入游戏主循环，游戏对象和内存修改只在游戏线程执行。
3. 后端在 `127.0.0.1:35271` 提供 WebSocket，只接受读取状态、复选框和本机
   阵营切换事件。
4. Tauri 客户端直接实现界面，不再加载 DLL 内嵌网页。
5. 每个 hook 启用前检查目标机器码，多个相关修改点按事务方式安装；失败时回滚。
6. 关闭功能或卸载后端时恢复安装前保存的字节。

最重要的入口：

- `src/backend/hook/hook.cc`：Syringe 入口
- `src/backend/hook/game_loop.cc`：主线程更新与服务初始化
- `src/backend/hook/hook_point.h`：地址和受支持原始字节
- `src/backend/hook/memory_api.cc`：写入、验证、恢复
- `src/backend/hook/trainer.cc`：协议路由、十一个开关和阵营控制的状态协调
- `src/backend/features/`：每个功能的独立实现
- `src/protocol/server.cc`：精简 WebSocket 协议
- `src/frontend/desktop/src/backend_session.js`：桌面客户端连接状态机
- `src/frontend/desktop/src/feature_catalog.js`：前端功能协议目录
- `src/frontend/desktop/src/main.js`：界面渲染

## 功能实现

### 随意建筑

只在 `0x004A8EB0` 跳过当前玩家的基地邻接/建造距离扫描，并返回该函数原生的
允许出口 `0x004A9063`。格子占用以及陆地、水面等地形适配仍走游戏原生判断。

旧版位于 `0x0047C9CD` 的第二个 hook 会把玩家的地形适配结果强制改为通用值，
从而允许陆地建筑跨地形放到水面等位置；这会产生其他联机客户端不认可的建造
结果并触发弹窗，现已从代码、修改点目录和兼容性检查中完全移除。

### 强制开启剧情输入

战役动作会把 `ScenarioClass::UserInputLocked` 复制到运行时输入锁
`0x00A8ED9C`。启用后每个更新周期只把这个本地运行时字节清零，不改关卡保存
状态，也不发送游戏事件。

同一开关会在 `TActionClass::Execute` 的内联分发以及三个独立动作函数中拦截
三个纯镜头动作：

- `MoveCameraToWaypoint`（动作 48，内联 `0x006DEDFF`，独立
  `0x006E26D0`）；
- `CenterCameraAtWaypoint`（动作 112，内联 `0x006DF795`，独立
  `0x006E2790`）；
- `JumpCameraHome`（动作 145，内联 `0x006DFDD6`，独立
  `0x006E2850`）。

三个内联分支直接转到该函数原生的成功出口 `0x006DFDDB`；三个独立函数则在
入口以 `AL=true; ret 0x10` 返回，严格复现各自的布尔返回值和栈清理。因此
触发器仍被视为执行成功，但不会启动镜头平移、立即居中或跳回基地。该修改不
拦截玩家滚屏，不拦截缩放，也不修改触发器、路点或同步状态。

战役也可以用队伍脚本动作 34 `Center Map On Team` 强制镜头跟随剧情队伍，
它不经过 `TActionClass`。该动作在 `TeamClass::AI` 的内联处理位于
`0x006E9ACF`，备用独立处理函数位于 `0x006EE100`。开启剧情输入解锁后，
两条路径仍按原生逻辑写入 `TeamClass::StepCompleted=true`，使同步的队伍脚本
继续前进，但不调用本地 `TacticalClass::FocusOn`。

持续跟随单位使用的是另一条本地状态。`DisplayClass::SetFollowObject` 位于
`0x004AEB30`，是接收一个 `ObjectClass*`、以 `ret 4` 返回的 `__thiscall`
setter。原始指令先把参数写入 `DisplayClass + 0x11A0`（`ObjectToFollow`），
再按参数是否为空写入 `DisplayClass + 0x119C`（`FollowObject`）。开启剧情
输入解锁后直接在 setter 入口以 `ret 4` 忽略新请求，同时清空启用前遗留的两个
字段。这样剧情不能在 50 ms 更新间隙内重新建立跟随。这些字段只属于本地
`DisplayClass`，不序列化也不发送联机事件；相应代价是该开关开启期间，玩家
主动建立的单位镜头跟随也会被忽略。触发器内联/独立动作、队伍脚本内联/独立
动作和跟随 setter 共九个
修改点事务化启停。

### 本地隐藏迷雾

同一个公开开关事务化启停三个本地 hook：

- 在 `0x004801F0` 跳过 `CellClass::DrawShroudFog` 的呈现函数；
- 在 `DisplayClass::ProcessClickCoords` 已完成只读判断后，清除本次本地
  输入路径的 shroud/fog 临时结果；
- 在 `FootClass::MouseOverCell` 保留具体单位已经判定有效的
  `Action::Attack`，允许向黑幕格进行对地强制攻击。

它不调用 `MapClass::Reveal`，不修改 `CellClass` 或阵营发现状态。任一 hook
安装失败时会回滚另外两个，不会留下只生效一部分的状态。

该函数的两个出口 `0x00480281`、`0x00480299` 都由调用约定清理两个栈参数，
必须使用 `ret 8`。`0x00480502` 的 `ret 0x0C` 属于从 `0x00480350`
开始的后一个函数，不能作为此 hook 的返回约定。误用 `ret 0x0C` 会在每次
绘制时多弹出 4 字节并破坏返回地址，已确认会跳入数据区 `0x00886FA0`
并触发 `C0000005`。功能保持默认开启。

黑幕点击仍由游戏原生拾取和指令路径处理。额外扫描得到的单位 ID 只用于状态栏
显示和“解锁所选单位建造权限”，不会由修改器注入游戏原生选择列表。

同一开关还在游戏主线程扫描四类运行时科技数组，只对 Tunnel 或 Teleport
locomotor，以及标记为 `IsSubterranean` 或 `Teleporter` 的类型临时设置
`MoveToShroud=true`。这是钻地车和超时空单位在通用黑幕点击已经放行后仍会
拒绝目的地的第二层配置限制。功能不改变 locomotor、目的地、寻路、地图格或
阵营视野。每项原值按指针和类型 ID 保存，并用场景文件名及 `UniqueID` 隔离
地图覆盖；关闭“本地隐藏迷雾”时恢复。

具体单位的动作解析器会先依据游戏配置的强制攻击键、武器、目标层和
`NoManualFire` 等条件返回 `Action::Attack`。但 FootClass 的公共
`MouseOverCell` 包装层随后在 `0x004DDE73` 检查真实黑幕，并把所有非零动作
降级为 `Move/NoMove`。这层包装会在光标判定和实际
`CellClickedAction` 下令时各执行一次，所以只修改外层光标结果无法生效。

合并后的开关只让包装层在底层结果已经是 `Action::Attack` 时跳到原生返回块
`0x004DDEC1`，其他动作仍执行原始黑幕降级。因此无武器、不能对地、禁止手动
开火等单位限制仍由原生/Ares 逻辑决定，实际点击也能生成普通同步地面攻击命令。
本功能不修改地图可见性、武器、伤害、目标对象或事件处理。

协议 ID 37 和 39 分别保留为旧“黑幕特殊移动”与“黑幕强制攻击”客户端的
兼容入口，但不再发布独立开关；两者都会路由到完整的“本地隐藏迷雾”功能。

### 隐身/钻地/伪装单位显示（测试）

`ObjectClass::DrawIfVisible` 在 `0x005F4B2C` 读取本次绘制的
`EvenIfCloaked` 参数；参数为假时，原函数会依据对象的本地
`NeedsRedraw` 标记跳过绘制。独立开关只在这个呈现入口中，对
`CloakState != Uncloaked` 或 `InWhichLayer() == Underground` 的
`TechnoClass` 把本次判断视为真。

载具还有第二道具体绘制出口：`UnitClass::DrawIt` 在 `0x0073CF3D`
比较 `VisualCharacter` 的返回值，等于 `VisualType::Hidden` 时直接退出。
这里仅对同一类隐身或地下对象继续执行载具绘制，不修改
`TechnoClass::VisualCharacter` 本身，因此选择、索敌、AI 和同步逻辑仍得到
原始返回值。

正在钻地移动的载具会被 locomotor 从地图图层列表移除。地下图层绘制结束点
`0x006D95A1` 增加一次只读补画：扫描原生 `TechnoClass::Array`，只处理
`Unit`、`IsOnMap=false`、`InLimbo=false`、存活且位于 `Underground` 的对象，
再调用原生 `DrawIfVisible`。不读取 Phobos 私有扩展内存，也不会把对象重新放回
地图或修改寻路状态。

此前把 `0x006F536F` 误判为步兵 SHP 本体出口。实际该地址位于
`TechnoClass::DrawExtras`：虚函数槽 `0x454` 是 `DrawVeterancyPips`，而且
当前 Phobos 在 `0x006F534E` 的 `TechnoClass_DrawExtras_Insignia` hook 会直接
返回 `0x006F5388`，因此根本不会执行该地址。绕过这里既不能恢复 SHP 本体，
在 Phobos 组合下也不可达；该无效 hook 已删除。

真正的 `InfantryClass::DrawIt` 从 `0x00518F90` 开始，完全隐藏步兵的问题发生
在更上游：其 `NeedsRedraw` 清除后不一定再被 Ground 图层提交给
`DrawIfVisible`。修复改为在原生 Ground 层结束时扫描
`InfantryClass::Array`，只处理仍在地图、非 Limbo、存活且
`VisualCharacter(false, nullptr) == VisualType::Hidden` 的步兵，再以
`EvenIfCloaked=true` 调用原生 `DrawIfVisible`。隐身过渡及已探测的
Shadowy 步兵不进入补画，因此保留原生过渡且不会被重复绘制。

原生 `InLimbo`、屏幕裁剪、图像选择和实际绘制路径仍会继续执行。功能不直接修改
`CloakState`、locomotor、`IsOnMap`、地图格或阵营视野；原生绘制器仍可维护本地
`NeedsRedraw` 和可选对象缓存。超时空移动本身不会被误当成一种需要显示的状态。

幻影坦克 `MGTK` 与幻影火箭炮 `PHNT` 使用 `DisguiseWhenStill`，不会进入
`CloakState` 分支。`UnitClass::DrawIt` 在 `0x0073D2E4` 先调用
`GetDisguise(true)` 替换真实类型，并立即按替换类型选择 VXL 或 SHP；树型伪装
因此甚至不会进入后面的 VXL 绘制器。同一开关跳过这段早期纯绘制替换。

Ares 在 `0x0073B4A0` 的 `UnitClass_DrawVXL_WaterType` hook 会重新选择绘制
类型，并直接返回 `0x0073B4DA`，不会执行原版 `0x0073B4AD` 的伪装替换块。
修改器因此在该 Ares 返回点检查 `EBX`：只有它精确等于
`GetDisguise(true)` 且不同于真实 `UnitClass::Type` 时才恢复真实类型；部署、
卸载、水面及 Ares 自定义类型保持 Ares 的选择。随后重放
`mov eax,[ebp+0x538]` 并继续原生 VXL 绘制。这避免了把 `TREE07` 等 SHP
伪装类型作为 VXL 类型解引用，同时不改变 `TechnoClass::Disguised`、伪装目标、
阵营检测或同步状态。五个绘制 hook 事务化安装和恢复，功能默认关闭。

### 本地解除镜头边界

只把镜头限制函数读取的四个地址操作数从 `VisibleRect` 指向 `MapRect`。
不执行战役动作 40，不改变真实可玩区域、地图格和寻路。

### 所有单位可选择

在 `ObjectClass::IsSelectable` 读取 `ObjectTypeClass::Selectable` 的位置安装
一个本地 hook，但只对带有 `AbstractFlags::Foot` 的步兵、载具和飞机，以及
白名单中的 `DisplayClass`、`ObjectClass::Select` 和 `TacticalClass`
鼠标/框选调用返回 `true`。建筑、AI、索敌、武器目标和其他模拟调用仍读取
原值；不再轮询类型数组，也不修改运行时类型定义或原生选择列表。

因此战役运行时加载且标记为不可选的单位仍可由本机鼠标选择，而存活、Limbo、
所属方、是否可控制和是否可下达命令等实例判定继续由游戏原生逻辑处理。功能
默认开启，取消勾选会完整恢复原始机器码。

框选使用 `0x004AC2B0` 的独立候选回调。它在所有权、矩形范围和
`IsSelectable` 通过后还会在 `0x004AC2D9` 调用 `CanBeSelectedNow`，因此
战役临时对象可能出现“点击可选、框选被拒绝”。第二个本地 hook 只让这次框选
回调中的 `FootClass` 候选通过；建筑重放原始虚函数调用，阵营、矩形、已选中
状态、图层以及实际命令校验均保持原生。

### 科技权限

阵营科技名单以 Mental Omega 官网阵营 roster 为基础，保存在
`scripts/mental_omega_official_tech.toml`；另由
`scripts/mental_omega_ai_tech.toml` 合并运行时补充 ID。其中包括 8 个可生产的
AI 战斗替身：
盟军 `AICLEG/AIHOWI/AITHOR/CRYOAI`，苏军 `AIMORA/SCHPAI`，焚风
`CLAIRAI/MADAI`。`AILOCK` 以及 `TechLevel=-1` 的 AI 脚本建筑明确排除。
该补充名单还固定加入焚风三个子阵营各自的高科技挂件：
Guild3 的 `FANANO_B`（Nanofiber Loom Expansion）、Guild1 的 `FACYBR_B`
（Cyberkernel Expansion）和 Guild2 的 `FACLDP_B`（Cloud Piercer
Expansion）。三个母建筑都声明 `Upgrades=1/IsPlug=true`，挂件分别通过
`PowersUpBuilding` 指向母建筑；阵营科技解锁会同时保留三个挂件，而不按当前
焚风子阵营只筛选其中一个。
官网 roster 中西风信标和猎杀机器人使用的是侧栏别名 `zbec/hskr`，并非
`TechnoTypeClass::Find` 可查找的类型；因此盟军补充名单还包含实际运行时类型
`ZTARGET/SUNB`。
另从 `INI/Game Options/Stolen Tech.ini` 的 `Prerequisite.StolenTechs`
段生成 `scripts/mental_omega_stolen_tech.toml`：盟军
`QUICK/LIONH/CHRP/AHVYBOT2`，苏军 `GRUMBLE/MAMM/SYCKLE/IDRAG`，厄普西隆
`TRACTOR/WORMQ/SEIZER/SALA`，焚风 `PHNT/SEITAAD/ARCH/RAMW`，以及四阵营
共用的 `CYCOM`。这些渗透高科技随玩家所属阵营科技一起解锁。
所属阵营按当前玩家的 `SideIndex` 映射为 Allied、Soviet、Epsilon、Foehn，
与选中单位所属阵营无关。

战役地图的临时规则不依赖上述静态名单。开启阵营科技解锁时，后端用
`CCINIClass` 加载当前 `ScenarioClass::FileName`，仅把地图文件中明确含
`Owner=` 的 `TechnoType` 段作为候选。归属关系不重新解析文本：游戏已经把
规则和地图覆盖合并进 `TechnoTypeClass::GetOwners()` 位掩码；后端按当前
`SideIndex` 枚举 `HouseTypeClass::Array`，用
`FindParentCountryIndex()` 构造同阵营国家掩码并进行匹配。这样既支持地图新建
类型，也支持地图对已有类型的 `Owner=` 覆盖，同时不会把只存在于基础规则、
且地图未声明 `Owner=` 的内部类型全部扫入侧栏。临时 ID 独立保存；退出场景、
同地图重开或切换地图时直接清除并从新场景重新枚举，不保留类型裸指针。

科技 hook 替换四个侧边栏枚举调用、一个状态调用和一个本地下单检查调用，
不替换 `HouseClass::CanBuild` 本体，也不定时轮询 cameo。

原生 `StripClass::RecheckCameos` 的工厂查找、`CanBuild` 和无效类型分支最终
都会汇合到 `0x006AA7B6`。后面的删除块若发现
`BuildType::CurrentFactory` 非空，会先生成 `EventType::Abandon`，再清空完整
的 0x34 字节 `BuildType`，因此会真实取消当前进度和队列。保护 hook 覆盖该
汇合点的 `mov eax,[esp+2C] / cmp [eax],edi` 完整 6 字节：从 ESI 指向的
`BuildType::ItemType/ItemIndex` 重新解析类型，已解锁或正在退役的类型直接进入
原生保留出口 `0x006AAA68`；否则逐条复现原始指令并在 `0x006AA7BC` 继续。
hook 使用 `pushad` 调用 `__cdecl` 只读判定，不读取、写入或重新绑定
`CurrentFactory`，也不生成游戏事件。

`SidebarClass::RecheckCameos` 在 `0x006A7D33` 对四个标签调用上述原生复查。
调用包装器完整保留返回值，只记录一次“侧边栏已刷新”事件；下一个正常游戏
循环仅检查当前解锁/退役 ID 是否缺少 cameo，并只补充缺项。该兜底用于覆盖
游戏在建造完成后触发的其他侧边栏重排，不删除或重建已有 `BuildType`，也不
绑定工厂，因此不是此前的 250 ms 轮询。

此前尝试通过 `SetFactoryForObject` 补绑的版本会按“队列包含该类型”把同一个
工厂关联到多个 cameo，实测可能令 UI 后续操作丢失队列和进度，现已完全移除。
生产队列、进度和 BuildType 仍由游戏原生生产路径维护。

取消科技解锁时，建造权限来源会立即移除，因此不能再开始或追加该 ID 的非法
生产。若 `FactoryClass::FindByOwnerAndProduct` 只读查询发现玩家的原生工厂中
仍有该类型（`CountTotal > 0`），ID 会暂时进入退役集合：保留原有 cameo 和
`BuildType`，但 `CanBuild` 与单机工厂搜索 hook 不再放行。游戏循环只检查这个
通常很小的退役集合；队列清空后才移除 cameo 并恢复无用 hook。该过程不进行
250 ms cameo 重建轮询；缺项校验只响应原生复查事件。该过程不写
`FactoryClass`、不重新绑定 `CurrentFactory`，
也不发送 `Abandon` 事件。

生产事件在 `ObjectTypeClass::FindFactory` 中还会通过 `0x005F79A3` 再次调用
`CanBuild`。该调用只在战役或遭遇战中对已解锁 ID 放行，所以地图覆盖的
`TechLevel=11/-1`、额外前置条件等不能阻止单机生产；LAN/Internet 保留原版
判断，避免只有一个客户端创建生产队列。上述 AI 战斗替身随所属阵营解锁一起
加入；渗透高科技的生产同样只在单机绕过地图额外限制。地图中显式声明
`Owner=` 且归属当前阵营的战役临时类型会由阵营科技自动加入；没有 `Owner=`
或不属于当前阵营的类型仍可在单机中通过“解锁所选单位建造权限”逐个添加。

三个权限来源分别保存。取消勾选会移除该来源，只有当某 ID 不再被任何来源
保留且游戏本身不可建造时，才移除其侧边栏图标；已有原生生产队列则按上面的
退役流程延迟移除。

“锁定当前建造科技”是独立且默认关闭的第三个来源。开启时只记录侧栏中当前
原生判定为 `Buildable` 的四类科技，以及已经由阵营/所选单位解锁的科技；
锁定期间，之后由这两个来源解锁或由原生复查新增且可建造的类型也会被记录。
这些 ID 复用同一个原生删除入口保护，不复制 `BuildType`、不重新绑定工厂，
所以刷新不会触发 `Abandon` 或清空生产进度。关闭锁定时，其他来源仍持有的
ID 不受影响；仅由锁定持有且存在队列的 ID 进入同一退役流程。LAN/Internet
中的生产事件仍执行原生工厂/科技检查，锁定不能令单个客户端创建非法队列。

### 驻军中立建筑可维修

`DisplayClass::DecideAction` 的维修模式位于 `0x006929C0` 开始的分支。
目标非空后，原版先调用目标的 `GetOwningHouse()`，再在 `0x006929E5` 调用
`HouseClass::IsControlledByCurrentPlayer`；通过后才继续调用
`CanBeRepaired()`、确认目标为 `BuildingClass`，并选择维修光标。实际点击在
`0x004AC0C3` 构造 `EventType::REPAIR`，使用当前阵营的 `ArrayIndex` 和目标
建筑，不是由修改器直接写维修状态。

独立开关覆盖第二次 `GetOwningHouse()` 的完整五字节调用序列
`8B CE FF 52 3C`（`0x006929DE`）。裸函数保留所有寄存器，只把这次调用的
`EAX` 返回值替换为只读判定结果：真实 Owner 必须是
`HouseTypeClass::MultiplayPassive` 标记的中立阵营，并且
`BuildingClass::Occupants` 中至少有一名步兵的真实 Owner 等于当前
`HouseClass::CurrentPlayer`。否则返回真实 Owner。

该实现不写 `TechnoClass::Owner`、驻军数组、生命值、维修标志或经济数据，也
不自行创建事件；原生可维修性、建筑类型检查、维修事件广播和事件处理全部保留。
因此驻军撤空或切换到其他控制阵营后资格会立即消失。联机是否接受这个由单端
放宽输入资格后生成的原生维修事件，仍取决于原版/Ares 事件处理；该开关默认
关闭，不宣称能绕过服务器或远端验证。

### 实验性阵营控制

`HouseClass::CurrentPlayer` 是位于 `0x00A83D4C` 的本机当前阵营指针。
`HouseClass::IsControlledByCurrentPlayer` 位于 `0x0050B6F0`：战役模式会接受
`IsHumanPlayer` 或 `IsInPlayerControl`，其他模式只比较传入阵营与
`CurrentPlayer`。对象选择、动作判断以及原生 `EventClass` 构造路径会读取该
结果或当前阵营的 `ArrayIndex`。

实验功能进入一局后记录最初 `CurrentPlayer` 的 `UniqueID` 和对象身份；用户
从桌面下拉框选择目标时，后端在游戏主线程重新从 `HouseClass::Array` 解析该
ID，调用 `MapClass::UnselectAll()`，再切换本机 `CurrentPlayer`。恢复也重新
解析原阵营，绝不保存并回写上一局的裸指针。切换只请求侧栏重绘，不重建 cameo
或生产队列。

该功能不修改 `TechnoClass::Owner`、`IsHumanPlayer`、
`IsInPlayerControl`、单位任务或 AI 状态。AI 因此会继续行动并可能覆盖玩家
命令。联机时原生输入可能以目标阵营索引生成并广播事件，但远端是否接受、是否
保持 CRC 一致尚无保证；功能明确标记为高风险实验项，而不是联机安全功能。
目标消失、换局或 DLL 在有效场景中卸载时会尝试恢复原阵营。

### 单位代理控制（不切换阵营）

对象选择入口的原生控制权调用位于 `0x004ABD50`、`0x004ABE2A`、
`0x004AC2BE`、`0x006927EE`、`0x0069283E`、`0x006DA6C0` 和
`0x006DA7AC`。`ObjectClass::Select` 的原生分组读取位于 `0x005F45AF`，
同类型多选过滤器入口位于 `0x00732580`。代理功能只在这些调用点接受仍在地图、
存活、非 Limbo、Owner 仍属于当前 `HouseClass::Array` 的 `FootClass` 对象，
以及 `IsArmed()` 的建筑。选中不同 Owner 的对象前调用原生
`MapClass::UnselectAll()`，因此一个选择组不会混合阵营；没有绕过可见性或对象
自身的动作检查。

通用 `TechnoClass::MouseOverCell/Object` 和点击动作中十二个
`IsControlledByCurrentPlayer` 调用点位于 `0x006FFF25` 至 `0x00700C49`。
载具另有自己的 `UnitClass::MouseOverObject` 与 `MouseOverCell` 覆盖：
七个对象动作调用位于 `0x0073FD93` 至 `0x007403F5`，三个地面动作调用位于
`0x007404BF`、`0x00740514` 和 `0x00740731`。其中 `0x007404BF` 是移动
进入通用判定前的第一道控制权门；未代理时外阵营载具会直接返回
`Action::None`。只有调用源是当前选中的合格外阵营对象时，这二十二个调用点的
判定视角才局部替换为源对象 Owner。
动作/路径点读取发送阵营的入口位于 `0x007007AC`、`0x0070086F`、
`0x006FFDE4`、`0x00646EE3`、`0x006FFC80` 和 `0x006FFE1B`；原生
`MegaMission`、目标事件和特殊动作仍由游戏构造，只把调用点使用的发送阵营
替换为经当次验证的 `source->Owner->ArrayIndex`。

该模块不全局 hook `EventClass`，不写 `HouseClass::CurrentPlayer`、对象
`Owner`、任务、生命值、AI 或生产状态，也不代理维修、出售、建造放置、侧栏
生产或超级武器。关闭功能会清空代理选择并事务式恢复全部 37 个 hook；换局时
不保存任何游戏对象裸指针。当前 Mental Omega 目标组合已经验证这组原生选择和
命令路径稳定，所以不再标记为实验功能；协议项 `ProxyUnitControl=42` 仍默认
关闭，AI 仍可能随后覆盖命令。

### 敌军飞机返航

桌面按钮发送一次 `recall_enemy_aircraft` 事件，由游戏线程枚举
`AircraftClass::Array`。敌军判定使用当前 `HouseClass::CurrentPlayer`：
排除本机可控阵营、`IsAlliedWith` 返回真的盟军、`IsNeutral()` 中立阵营，
并忽略死亡、Limbo、离图或生命值为零的飞机。

每个符合条件的飞机都使用其真实 `Owner->ArrayIndex`、目标 ID/RTTI 构造
`EventType::DEPLOY`，再通过原生 `EventClass::AddEvent` 放入发送队列。这与
逐架选择后按部署键的同步事件相同；战斗机可返航，运输机可按类型原生行为就地
空降。模块不依赖单位代理开关，不修改选择、Owner、任务、乘员、生命值、AI 或
locomotor；队列容量不足时只返回实际成功排入的数量。

## 会话规则

后端每次加载时默认启用：

- `BuildEveryWhere`
- `ForceEnableInput`
- `LocalClearShroud`
- `SelectAllUnits`

另外六项默认关闭。桌面客户端允许在游戏尚未启动时预选，连接后应用；游戏进程
退出后会清除客户端中的额外选择并恢复默认值。没有 `localStorage`、记录文件或
自动回放。

## 联机不同步归因

`SYNC*.TXT` 中 `Event Type=1C` 是 FrameInfo 校验事件。`ID` 和事件里的 CRC
表示本机正在与哪一份远端校验值比较，并不等于已经证明该玩家有错。只拿到一台
电脑的日志时只能确认“双方在该帧状态不同”，无法区分本机修改器、远端修改器、
地图脚本差异或其他玩家环境。

可靠归因必须收集同一局、同一错误帧的至少另一位玩家 `SYNC*.TXT`：若多个正常
客户端的本地 CRC 一致而本机不同，才可归因到本机；若多个客户端都指向同一远端
CRC，则更可能是该远端异常。`syringe.log` 的退出码为 0 且没有异常报告时属于
游戏检测到不同步，不应描述为 DLL 崩溃。

## 部署

```powershell
cmake --preset windows-x86
cmake --build --preset release --parallel
powershell.exe -NoProfile -ExecutionPolicy Bypass `
  -File .\scripts\deploy_mental_omega.ps1 `
  -GameDirectories 'D:\Games\Mental Omega', 'D:\Games\Mental Omega safe'
```

脚本复制 DLL、后端 TOML，并在桌面客户端已经构建时一并复制客户端 EXE，
所有产物均校验 SHA-256。若游戏进程锁定 DLL，脚本会写入 `.pending` 并在
进程释放文件后自动替换；当前进程不会重新加载 DLL，新版本从下一次游戏启动
生效。
