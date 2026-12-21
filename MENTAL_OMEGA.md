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
EXE、Ares 和注入表哈希、76 个功能修改点和 13 处额外指令的原始字节，
并检查功能修改点是否与 `Ares.dll.inj` 重叠。检查失败时不应加载 DLL。

## 运行结构

1. Ares/Syringe 通过 DLL 中的 Syringe hook 段加载后端。
2. 后端挂入游戏主循环，游戏对象和内存修改只在游戏线程执行。
3. 后端在 `127.0.0.1:35271` 提供 WebSocket，接受 `get_state`、`checkbox`、
   `control_house`、`recall_enemy_aircraft` 和只读的 `inspect` 请求。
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
- `src/protocol/inspection.h`：只读查询校验与快照格式
- `src/frontend/desktop/src/backend_session.js`：桌面客户端连接状态机
- `src/frontend/desktop/src/feature_catalog.js`：前端功能协议目录
- `src/frontend/desktop/src/main.js`：界面渲染

## 功能实现

### 随意建筑

保留 `0x004A8EB0` 的当前玩家基地邻接和建造距离检查处理，沿用原生允许
出口 `0x004A9063`。7.30.2 还处理了两个独立的本地建筑黑幕判定。它们与
距离检查一起启停，不依赖「隐藏迷雾」。

- `0x0047ED79` 逐格计算预览颜色。将本次黑幕查询的返回值视为零后，游戏继续
  执行升级组件判断或 `0x0047EE93` 的地形、占用检查。
- `0x004A9161` 是当前玩家建筑占地循环的黑幕查询。其结果由 `0x004A94DA`
  保存为第二个放置条件，鼠标释放在 `0x004ABAB2` 读取此条件。

两处都校验完整的调用、测试与条件跳转，只改变返回后的本地测试。共享的
地图查询、实际可见性、建造事件、工厂和生产进度均保持原样。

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
两条路径只跳过本地 `TacticalClass::FocusOn`。7.27.0 的独立入口重放函数
序言后跳回 `0x006EE196`（原生镜头调用的下一条指令），脚本完成标志仍由
游戏原生收尾逻辑处理，修改器不再直接写入 `TeamClass::StepCompleted`。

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

面板上的「隐藏迷雾」统一管理五个游戏内处理点和两个 Ares 鼠标处理点。

- 在 `0x004801F0` 跳过 `CellClass::DrawShroudFog` 的呈现函数；
- 在 `DisplayClass::ProcessClickCoords` 已完成只读判断后，清除本次本地
  输入路径的 shroud/fog 临时结果；
- 在 `FootClass::MouseOverCell` 保留具体单位已经判定有效的
  `Action::Attack`，允许向黑幕格进行对地强制攻击。
- 保留钻地和传送单位的本机移动光标判断与点击复核。
- 支援技能在战场和雷达共用的鼠标路径中处理黑幕和光标。

它不调用 `MapClass::Reveal`，不修改 `CellClass` 或阵营发现状态。任一 hook
安装失败时按逆序撤销本次改动。关闭时先恢复支援技能的两处处理点。

`CellClass::DrawShroudFog` 的两个出口 `0x00480281`、`0x00480299` 都由调用约定清理两个栈参数，
必须使用 `ret 8`。`0x00480502` 的 `ret 0x0C` 属于从 `0x00480350`
开始的后一个函数，不能作为此 hook 的返回约定。误用 `ret 0x0C` 会在每次
绘制时多弹出 4 字节并破坏返回地址，已确认会跳入数据区 `0x00886FA0`
并触发 `C0000005`。功能保持默认开启。

黑幕点击仍由游戏原生拾取和指令路径处理。仅当启用旧版桌面接口时，额外拾取的
单位 ID 才用于状态栏显示。科技解锁只读取真实选区，拾取不会改变选区。

7.27.0 移除了对类型字段 `MoveToShroud` 的临时修改和恢复表。该字段并非
单纯绘制参数，且 `ScenarioClass::UniqueID` 随新对象创建而递增，不能作为
恢复表的对局键。7.29.0 在 `FootClass::MouseOverCell` 的 `0x004DDE85`
读取动作判定：EAX 为当前类型，仅把本次读出的 CL 与钻地、传送标志及
两类 locomotor 的匹配结果合并。在 `0x004DDE8B` 继续原生地形检查。
没有向类型、位置、地图格、队列或寻路状态写入数据。

7.30.2 补齐了普通地面点击后的二次判定。游戏在 `0x004D806F` 请求目标格时，
会在 `0x004DE26B` 再读一次原始 `MoveToShroud`。即便光标已接受移动，原始值
为假且目标位于黑幕时仍会返回无效格。新版仅在返回点为 `0x004D8074`、
动作是 `Move` 且目标格通过原生有效性检查时，沿用光标的钻地和传送判定。
其他调用保留原始值。后续目标格选择、通行性和移动指令均交由游戏处理。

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

#### 支援技能的黑幕选点（7.31.4）

隐藏黑幕图像后，部分技能仍按本局合并的 `SW.FireIntoShroud=no` 拒绝落点。
Ares 3.0 的战场和雷达鼠标入口分别从模块偏移 `0x35A5D` 和 `0x34D39`
调用同一选点函数。以下地址均为相对已加载 Ares.dll 的偏移。

- `0x33F4B` 原本调用 `MapClass::IsLocationShrouded` 的转发函数。
  适配函数保留 ECX 中的地图对象和栈上的坐标指针，返回时清理四字节。
  只在本机对局有效、当前支援类型存在、坐标合法且格子与当前地图匹配时，
  才忽略本次黑幕结果。随后仍由 Ares 的目标检查决定落点是否可用。
- `0x33F9A` 是光标登记前读取黑幕许可的位置。仅允许绘制已选好的光标，
  保留接受或拒绝的光标编号和原有动作结果。其他条件不满足仍显示禁止。

安装前核对 Ares 导出、调用上下文和原始字节。无需读写地图 INI，不更改
技能类型、充能、阵营视野、AI、同步事件或实际发射过程。具有独立脚本限制、
需要特定目标或使用不同选点路径的技能仍可能无法施放。

### 心灵意图线（7.31.1）

协议 ID 43，7.37.0 起默认开启，点击面板切换。保留原生心灵感应的
范围、显示方式和开关。新增图层复用战场合成回调，在游戏消息和战术面板下方
绘制，不增加 Hook，不修改房屋关系、目标、命令、视野、探测半径或寻路。

在游戏线程读取当前对局的单位、类型、阵营、武器和地图格。排除己方、盟友、
被动中立和观察者。排除死亡、离场、下沉、坠毁和未通过有效性检查的对象。
满足下列任一条件的单位进入显示范围。

- 飞机、飞行或跳跃喷气类型、空中运输及按航空器处理的移动单位。
- 舰船、潜艇和使用水面移动方式的海军单位。
- `Category=LRFS` 或按当前对局规则识别为攻城用途的类型。战役、临时地图
  和自定义地图中的新增单位共用同一套判断，无需单位 ID、名称或地图路径。
- 当前等级可用武器槽的最大规则射程大于 2560 个游戏长度单位（10 格）。
  读取本局加载的规则数据，包括地图覆盖。不按单位与当前目标之间的距离筛选。

攻城识别逐个检查当前等级的对地攻击槽位，兼顾部署射击、导弹生成、
对建筑的相对效果，以及弹道、最小射程、范围效果和破墙能力的组合。
不同槽位的特征分别判断，精英槽位为空时回退到对应的普通槽位。未部署时
也检查一层有效的 `DeploysInto` 建筑形态。类型和等级的判断结果只在一次
采样中复用。地图脚本若赋予单位特殊用途，而规则与普通短射程单位相似，
可能出现漏判或误判。

每次采样只解析本局有效的 `Target` 和 `Destination`。未知指针只与对象表和
地图格表比较，匹配前不解引用。绘制快照只保存像素坐标和线型。投影函数在
可视范围判断之前写入两个屏幕坐标，绘制时再扣除当前镜头偏移。两端都在屏外
但穿过视口的线段仍可见。切换阵营、换局、关闭功能或失去焦点后清空旧快照。

### 假建筑标记（7.38.0）

MO 3.3.6 的规则中，YACXST、YATXCH、YAPPXT 的 FakeOf 分别指向
YACNST、YATECH、YAPPET。代码只在当前 BuildingTypeClass 类型表中匹配两端，
不按名称猜测。场景键优先，空值、自引用和无效引用均不标记。若基础规则或地图
无法从本机文件或 MIX 中读取，只使用能读到的数据。

隐身开关启用时，按对局缓存类型表下标，每次采样重新从当前建筑数组检查对象和类型。
只保留投影后的坐标。关闭隐藏迷雾时跳过黑幕或迷雾中的建筑。
标记位置按建筑占地中心与美术高度估算，地图自定义图像可能存在偏移。
绘制与意图线、布阵预览共用战场图层，不增加挂接点或修改伪装和选取规则。

### 间谍与伪装步兵头标（7.40.1）

原隐身步兵补绘要求 `VisualType::Hidden`，仅变装的步兵可以仍由原生流程正常提交。
头标单独读取 `InfantryClass::Array`、`InfantryTypeClass::Array` 与真实所属阵营。
敌方 `Agent` 优先显示「间谍」，其余敌军只在实例 `Disguised` 为真时显示「伪装」。
不以 `Infiltrate`、`CanDisguise`、`PermaDisguise` 推断当前伪装状态。
不解引用伪装类型或虚假阵营，不补画第二个步兵模型，不改变伪装步兵原生点击判定。

验证时对照敌方间谍的未伪装与已伪装状态、其他步兵伪装和解除、装载和卸载、己方和盟友、
迷雾开关、切换阵营及重新开局。离线条件和渲染测试无法替代游戏内对象验证。

### 隐身显示与交互（7.31.3）

主页上的「隐身显示与交互」使用协议 ID 38。六个绘制点和三个点击处理点由
`HiddenUnitDisplay::SetEnabled` 统一安装。全部成功后才显示开启。
任一位置校验失败时按相反顺序撤销本次改动。关闭时先停止点击处理，
再恢复绘制，清空待显示的信息和本机预览。

ID 38 自 7.31.0 起默认开启。7.27.0 在补画前增加容器容量、当前类型表、所属阵营、
存活和坠毁/沉没检查。不直接修改隐身、伪装、阵营或地图发现状态。
原生绘制仍可能更新本地重绘和拾取缓存，不能据此承诺联机一定同步。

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
7.29.0 进一步验证 `DrawIt` 调用了槽位 `0x50C`，经 `0x0041C090`
进入 `TechnoClass::DrawObject`。该函数在 `0x00705E24` 再次查询视觉状态，
表项 5 直接返回。仅在本次补画对象等于 ESI 且 EAX 为 Hidden 时，将局部结果
改为 Normal，再重放原始 ECX 读取。返回后立即清除临时引用。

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
`Disguise` 且不同于真实 `UnitClass::Type` 时恢复真实类型。部署、卸载、水面
及 Ares 自定义类型在当前类型表和有效动画检查通过时保持其选择。随后重放
`mov eax,[ebp+0x538]` 并继续原生 VXL 绘制。这避免了把 `TREE07` 等 SHP
伪装类型作为 VXL 类型解引用，同时不改变 `TechnoClass::Disguised`、伪装目标、
阵营检测或同步状态。原生 VXL 路径用 HVA 帧数作除数，因此对缺失动画、
零帧及失效类型回退到自身有效模型。自身模型也不可用时走已核验的
`0x0073C5DC` 原生返回路径。

#### 点击查看与强制攻击

仅在战场普通左键松开时检查本机画面。
原生鼠标已命中其他对象、已探测、拖框、放置、维修、出售、规划、信标、
超级武器、聊天或按住强制操作键时保留原动作。屏幕上多个候选距点击点
相同时保留原动作。仅处理在地图上、存活、完全隐身并处于隐藏显示状态
的移动单位。原有黑幕特殊移动和钻地绘制不变。

无己方选区时，在本机「单位详情」显示单个目标，每 100 毫秒按对局、
单位、类型和所属阵营重新核对身份。恢复可见、单位消失、切换阵营、换局、
关闭面板或选择己方单位后清理预览。预览只保存编号和显示数据，不写
`CurrentObjects`，也不作为科技解锁、代理控制或协议查询的选择来源。

己方选区点击地面或水面隐身敌军时，只取松开时的所在格。引擎使用原有
对地攻击检查，按每个选中对象的结果处理。不能攻击的成员不改为移动。
点击可以产生正常的游戏同步指令，仍受地形、目标层、单位本身和当前战场
条件限制。没有后续自动追踪或再次点击，也不会赋予实际反隐探测能力。

支持的游戏版本在
`0x0069328B` 从战场左键松开分支调用原函数，ECX 为显示对象，
五个栈参数由被调用者清理。按下位置来自 `0x004AC345` 之后保存的
战场坐标。仅在本次格子动作处理期间，`0x00700668` 的首个强制攻击键
查询可返回按下。其他时候沿用输入管理器结果，不写系统键盘状态。
`0x004AE927` 调用每个单位的格子动作，核对来源、动作与目标格。
转换时对象参数始终为空。未命中、取消或拒绝时仍由游戏完成鼠标释放。

### 本地解除镜头边界

只把镜头限制函数读取的四个地址操作数从 `VisibleRect` 指向 `MapRect`。
不执行战役动作 40，不改变真实可玩区域、地图格和寻路。

### 所有单位可选择

在 `ObjectClass::IsSelectable` 读取 `ObjectTypeClass::Selectable` 的位置安装
一个本地 hook，但只对带有 `AbstractFlags::Foot` 的步兵、载具和飞机，以及
白名单中的 `DisplayClass`、`ObjectClass::Select` 和 `TacticalClass`
鼠标/框选调用返回 `true`。建筑、AI、索敌、武器目标和其他模拟调用仍读取
原值；不再轮询类型数组，也不修改运行时类型定义或原生选择列表。

因此战役运行时加载且标记为不可选的单位仍可由本机鼠标选择。实现直接判断游戏
当前创建的对象，不读取 `MapsMO`、`spawnmap.ini` 或固定单位 ID，换图后会自然
适用于新对象。

地图放置的运输机和部分脚本飞机还可能带有实例 `TechnoClass::Spawned`。原版在
`DisplayClass::DecideAction+0x156`（`0x00692766`）阻止生成选择动作，并在
`ObjectClass::Select+0x58`（`0x005F4578`）再次阻止加入本地选择列表。两个位置
原始字节均为 `8A 87 D4 03 00 00`。新增 hook 只在当前候选带
`AbstractFlags::Foot` 时把这两次本地读取视为 `false`，不会写回 `Spawned`；
建筑、AI、模拟侧读取以及死亡、Limbo、迷雾、离图、坠毁、传送和命令校验仍按
原生逻辑处理。功能默认开启，取消勾选会事务式恢复全部四处原始机器码。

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

7.30.1 覆盖 Mental Omega 3.3.6 使用的 Ares 3.0 动态侧栏。Ares 接管
`0x006AA600` 后会跳过原版移除分支。绘制和复查读取 Ares 模块内
RVA `0xC1B88` 开始的四个动态向量，步长 `0x18`，各行大小 `0x34`。
运行时核对导出、重定位后的 Items 和 Count 操作数、移除判定入口及调用字节。
读取前校验容量、计数、内存区域和游戏标签页计数。列表更新期间若计数
不一致，等待下一次有效采样，不读旧数组。

Ares 的首次删除判定和后续压缩判定分别在 RVA `0x2C6C1` 和 `0x2C6E1`
调用同一个 `__stdcall` 函数。对保留中的图标返回保留，其余沿用原判定。
主动撤销最后一个来源、确认没有在产订单且原生不可建造时，仅允许原生复查
移除该类型。两个调用点纳入同一安装和恢复流程，磁盘上的 Ares.dll 保持原样。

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
250 ms cameo 重建轮询。复查、列表变化或临时补回失败会触发缺项校验。该过程不写
`FactoryClass`、不重新绑定 `CurrentFactory`，
也不发送 `Abandon` 事件。

生产事件在 `ObjectTypeClass::FindFactory` 中还会通过 `0x005F79A3` 再次调用
`CanBuild`。该调用只在战役或遭遇战中对已解锁 ID 放行，所以地图覆盖的
`TechLevel=11/-1`、额外前置条件等不能阻止单机生产；LAN/Internet 保留原版
判断，避免只有一个客户端创建生产队列。上述 AI 战斗替身随所属阵营解锁一起
加入；渗透高科技的生产同样只在单机绕过地图额外限制。地图中显式声明
`Owner=` 且归属当前阵营的战役临时类型会由阵营科技自动加入；没有 `Owner=`
或不属于当前阵营的类型仍可在单机中通过“解锁所选单位建造权限”逐个添加。

7.31.5 仅保留阵营、所选和科技库三种解锁来源。Alt+U 逐次追加真实选区首项，
面板中的「清空所选解锁」只清空所选来源。刷新时自动补回仍被任一来源保留的图标，无需额外开关。
原生科技不会因为曾经出现在侧栏而获得额外权限。撤销最后一个来源时，原生
可建造项仍保留，已有生产队列按上述退役流程处理。联机生产仍执行原生检查。

### 驻军中立建筑可维修

7.40.6 校正 DisplayClass::DecideAction 的模式分支。原先的 0x006929DE
位于 SellMode，原生分支返回 12 或 14。该处现已恢复原样。扳手分支从
0x006927CD 读取 RepairMode，禁止时返回 15。鼠标下的 ESI 可指向任意
ObjectClass，因此只在确认实际建筑类型并核对本局列表后读取驻军。

- 0x006927E7 的五个字节 `8B CE FF 50 3C` 是第二次虚调用。保留原始
  GetOwningHouse() 结果，仅对中立且有当前阵营存活驻军的建筑提供当前阵营
  作为这次本机查询的结果。保留紧随其后的控制判断，独立于 Alt+P。
- 0x006927FB 的六个字节 `FF 92 94 00 00 00` 是本机 CanBeRepaired()
  调用。保留原生成功。原生拒绝时重新核对当前阵营或中立建筑、己方存活驻军、
  可驻军、受损、Repairable、非特殊建筑等条件，仅补充 ClickRepairable=no
  的民房扳手判定。保留满血、施工、出售、撤空驻军、其他阵营建筑和无效对象
  的原生行为。不缓存对象指针，不修改建筑类型或原生虚表。

两处按原始字节验证并成对安装、失败回滚、关闭恢复。7.40.6 根据用户确认的
范围扩展了本机扳手判断。选择维修、生成原生 REPAIR 事件、联机验证、扣款和
实际维修全部交给游戏。未写入归属、驻军、类型标志、资金、生命值或维修状态。
看到可用的扳手不保证游戏会接受维修。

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

7.37.1 对照 GitHub 的 [首次提交](https://github.com/QuietCompass/mental-omega-RA2-cheat/commit/114643b0087efd9e153a848923d38be7db58c932)
核对了单位代理实现。该提交的 CMake 项目版本为 7.24.5。代理源文件、头文件和
37 个代理挂接点与首次提交一致。后续版本在本机增加了隐身点击识别。

开启单位代理时，若选区非空，普通地格点击的原始动作为 `Action::Move`、有目标格且
没有对象参数，优先按原参数调用游戏左键释放函数一次。此路径不执行二次隐身拾取。
保留原有修饰键、强制攻击作用域和其他动作处理，不把禁止移动转换为允许移动。
日志只记录本次原生调用前后本机事件环计数或尾位置是否改变，未新增对局命令。
本机事件环出现变化不能证明联机命令生效。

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
生产或超级武器。关闭功能会清空代理选择并事务式恢复全部 39 个挂接点。
换局不保存任何游戏对象裸指针。协议项 `ProxyUnitControl=42` 仍默认关闭。

7.40.5 新增两处本机光标查询。受支持的 3.3.6 程序在 `DisplayClass::DecideAction`
先取一个代表单位，再分别调用对象或地格的鼠标查询。两处都用 EAX 传入代表，
覆盖的原始指令是 `mov ecx,eax` 与虚表调用。适配器恢复 ECX 后尾跳转，
保留原始目标、迷雾和修饰键参数。对象查询清理 8 字节，地格查询清理 12 字节。
调用点、前置字节和冲突检查记录在兼容性脚本。仅在代表给出空动作或禁止移动，
且选区全属同一敌对电脑的有效移动单位时，才查询其他成员的原生动作。
不改原有点击分发、事件构造或原生执行检查。

`Proxy cursor` 记录选区大小、目标种类、代表动作、最终动作、额外查询数和整组检查结果。
动作 0 为空、1 为移动、2 为禁止移动、5 为攻击。相同结果去重，每次开启最多记录 16 次。
光标返回可用动作不能证明联机执行成功，AI 仍可能随后覆盖指令。

### 敌军飞机返航与地图运输机投送

桌面按钮发送一次 `recall_enemy_aircraft` 事件，由游戏线程枚举
`AircraftClass::Array`。敌军判定使用当前 `HouseClass::CurrentPlayer`：
排除本机可控阵营和 `IsAlliedWith` 返回真的盟军。中立对象只有运行时类型为
`Category::AirLift`，并且 `HasPassengers` 或当前任务为
`ParadropApproach` / `ParadropOverfly` 时才作为活动空降运输机纳入，从而避免
把中立导弹或飞行特效误当成运输机。两类对象都忽略死亡、Limbo、离图或生命值
为零的实例。

每个符合条件的飞机都使用其真实 `Owner->ArrayIndex`、目标 ID/RTTI 构造
原生目标事件，再通过 `EventClass::AddEvent` 放入发送队列。敌军战斗机继续
使用单个 `EventType::DEPLOY`；活动空降运输机必须先确保发送队列至少有两个
空位，再依次发送 `EventType::IDLE` 和 `EventType::DEPLOY`。前者复用停止命令
处理清除既定投送航线，后者再尝试就地空降。模块不依赖单位代理开关，不修改
选择、Owner、任务、乘员、生命值、AI 或 locomotor；地图脚本仍可能在后续帧
重新赋予航线，队列容量不足时只返回完整排入的飞机数量。

### 通过移动和停止转向（7.35.0）

坦克旋转沿用协议编号 45，7.37.0 起使用 `Alt+R`。旧版车身与阴影矩阵两处绘制挂接已经删除。
转向使用沿岸布阵的原生 Move 路径。游戏确认该车正在向指定格移动后，
只读 `PrimaryFacing.Current()` 和车辆位置，满足条件时发送本车的原生 IDLE 事件，
与游戏 S 停止命令一致。每次提交前重新验证原阵营、对象和目的地，避免干预新的玩家命令。

常规停止角度约 34 度。移动指令经过至少 4 个游戏帧才观测到时，
提前到约 11 度。任一坐标轴移动达到八分之一格或确认后经过 12 帧时也会尝试停止。
实际角度和位移取决于原生移动及指令延迟。邻格方向来自游戏的 CellSpread 表。
本机不写朝向、位置、移动器、任务或路径。离线测试覆盖模拟转速、延迟、拥堵和手动接管，
实机联机表现仍须通过对局确认。

### 空规划对象与持续旋转（7.34.1）

观察到普通警戒单位在没有目标、目的地、待发任务或导航路径时仍有
`PlanningToken`。此时 `OwnerUnit` 指向自身，`PlanningNodes.Count` 为零。
将令牌存在等同于正在行军，会同时阻止自动清场的搜索和回撤的起点记录。
两处共用基于实际任务和节点数量的待机判断。

7.34.1 中的本机旋转采用开启时的原阵营和车辆数字 ID 记住选区。7.35.0 保留名单，替换绘制方案。

### 自动清场（7.36.1）

读取当局 TerrainClass、BuildingClass、UnitClass 及对应类型表。树木和灯杆都可能
使用 `Armor=tree`，不可选的物件也可能可受伤。排除水面、矿树、隧道填充等。
建筑类型的 `CanBeOccupied` 优先于所有住宅和布景识别规则。能驻军或已有驻军都跳过。
灯塔与灯塔栈桥分别判断，保留中立归属、功能、占领属性及物件和地基格的任务标记检查。
车辆须为中立、空载、无武装、非生产用途的民用地面车，检查当前格
和任务标记。规则合并结果来自本局类型对象，换局不保存任何类型指针。

`Explosion` 列表也用于无伤害的销毁动画。建筑和车辆若带 `Explodes`、非规则默认
`DeathWeapon` 或带伤害的销毁动画则跳过。另排除燃油、弹药等危险名称。
地图脚本、间接溅射及周边连锁爆炸仍可能造成伤害。

对象攻击只使用游戏原生 MegaMission 构造函数，目标为经过复核的物件，
目的地和跟随对象为空。距离用于排序，游戏处理实际接近和射程。玩家命令通过
本机事件环只读观察，接管成员退出清场。停用时只对仍有清场任务的成员提交
原生 IDLE。无需新挂接点，不写单位归属、生命值、任务、路径或地形数据。

### 残血自动回撤与旧版体素旋转（7.33.0，旋转绘制已移除）

`ObjectClass::IsRedHP` 在 `0x005F5CD0` 读取当前生命与类型强度之比，比较
`RulesClass + 0x1708`。回撤使用本局 ConditionRed 和 ConditionYellow，避免反复触发。
`MapClass::GetThreatPosed` 将两个格坐标各除以 4 后查询阵营表，岸线、占位及辐射
仍需单格判断。回撤独立读取当局对象类型，使用单位自己的速度类型和通行区判断，
复用沿岸布阵的原生移动事件，不写生命值、任务、队列或路径。

`UnitClass::DrawVXL` 中 EBP 为当前单位。两个 locomotor 虚调用返回后，本地
复制函数将矩阵放在栈上。车身 `0x0073B5DB` 和阴影 `0x0073C2C5` 都在下一次
复制 12 个浮点数之前。两处共用栈桥，保留通用寄存器、标志、x87 和 SSE。
只在选中且空闲时旋转栈上两列基向量，并使用本次绘制的无缓存键。原始字节、
前置调用、后续复制及 Ares 冲突检查均由兼容性脚本验证。离线测试使用模拟绘制栈。

### 快速方阵（7.37.0）

Alt+S 与面板共用一次性布阵操作。复用沿岸布阵的地格拾取、Composite 绘制以及
原生 Move 事件。基于当前选区与本局步兵、车辆和舰船对象表验证所属方及移动能力，
确认时重新读取选区和通行条件。每个落点仅分配一次。事件环满时保留待发送位置和
选区中的索引，每批重新核对单位身份，不跨帧保存游戏对象指针。
不自动释放超时空传送，不改技能范围、所有权、坐标、寻路或生产状态。

### 沿岸布阵（7.32.2）

7.37.0 起从主页点击「沿岸布阵」。沿用游戏现有窗口的输入分派和 Composite
绘制，不新增修改点。鼠标位置从 WWMouse 读取。原生点选逻辑在 0x69238E
调用 TacticalClass::CoordsToCell，传入含视口偏移的屏幕点。该 thiscall
以 ECX 传入视图，栈上传入输出格和屏幕点，ret 8。这里直接使用完整画面坐标。
绿色菱形取格中心的投影，跟随镜头并裁剪到战场。意图线开关不影响预览。

规划器检查当前地图及合并后的移动规则。跳过桥、岩石和悬崖，检查岸格与水侧
高度、斜坡和两栖通行条件。连续沙滩需要连通水域。若两个临岸格在屏幕上仅
上下或左右尖角相接，同时它们之间的陆地与另一侧的水或沙滩对角连通，
则把这个陆地格也计入第一排，沿相邻边排成连续的折线。已占用的格子保留
轮廓连通性，不向其重复下令。鼠标吸附范围为 8 格。

7.32.2 按陆地格和面向水域的边共同记录岸线。沿水陆交界行走，直线时前进到下一格，
外弯时沿同一格转向，内弯时保留斜接补位格。单击从吸附点向两侧扩展，拖动时只取两端
之间的岸段。遍历完成后再合并相同站位，避免三面临水的突出格被内侧捷径绕过。
闭合岸线的两路搜索汇合时仍检查中间的斜角。不同方向、反向拖选和已占用的弯口
都使用同一规则。程序识别地形上的可达落脚点，不读取运输艇的决策或改变卸载逻辑。

分配时复核载具、步兵及各自的类型表。使用各单位的移动类型、移动区、占位
和原生可达性。步兵也按一格一个单位分散，已就位的单位可以保留本格。
第一排优先地面载具，其次为运行时类型 `Crushable=no` 的步兵，再由其他步兵
补位。仅在部署时获得的防碾压能力不计入移动优先级，不写单位或类型的属性。
必要时沿可行的换位路径调整站位。分配第二排时不能用低优先级单位替换前排
高优先级单位。两排均满时不为剩余单位下令。

预览只保存对局、阵营和选中单位的 ID、坐标及投影点。确认时重新验证活动对象表、
原始玩家、选区和地形。按原生 0x646EF0 的调用约定构造 EventClass 的
MEGAMISSION，构造函数 0x4C6860 是 thiscall，ret 0x28。Mission 为 Move，
Target 和 Follow 为空，Destination 为独立地图格，交给本机的原生出站指令列表。
不写单位坐标、所有权、任务、目标、AI 状态或生产数据。指令列表已满就停止，
不在后续帧补发。结果计数包含已就位和已提交的单位，最终执行及寻路由游戏负责。
多人同步仍需实际对局验证。

### 游戏内战术面板（7.30.0）

7.28.0 默认关闭桌面连接，仅向游戏目录发布 DLL 和配置。窗口过程处理按键与
鼠标操作。仅在前台对面板开关键补检按下沿，不对命令按键进行轮询。
7.30.0 支持整行操作、下拉选择、拖动、折叠和缩放。输入和数据采样分开调度。
完全隐藏时反馈条只复制 38 像素高的缓存，不阻止鼠标操作。
单位代理、飞机命令、阵营预选和切换使用 7.24.5 原有入口。预选只记 ID，确认前按当前阵营表复核，
5 秒超时、关闭面板、失焦或换局时失效。快捷键不新增原生事件发送路径。

`GScreenClass::Render` 在 `0x004F455D` 的 `E8 3E 04 0E 00` 调用
`MessageListClass::Draw`（`0x005D49A0`，ECX=this，无栈参数）。先调用
原方法一次，再于光标绘制和最终输出前向 `DSurface::Composite` 复制缓存。
只接受匹配的 16 位 RGB565/555 表面，校验尺寸、掩码、行距后按行写入。
离屏 GDI 绘制不创建窗口。未成功画出时不接管菜单交互。

现有游戏窗口在其所属线程接收快捷键；失焦、聊天或对局切换时清空输入。
查看科技库和切换筛选条件不改变权限。确认解锁时重用下述命令校验。
科技来源按对局 epoch 及当前阵营隔离，不以持续增长的场景对象序号清空。
`test_inspection_server.exe --test-menu` 通过模拟对局验证菜单和离屏绘制；
这不等于独占全屏和联机实测。

### 科技库与选择追加（7.26.0）

科技库显示本局四类运行时类型，按需另读 `TechnoClass::Array`，统计在地图
上存活且非 Limbo、非沉没或坠毁的实例。计数使用当前真实类型，不以地图
文件是否存在同名节为限。仅在科技页采样，不在每帧扫描。

读取与操作分开。显式的 `unlock_tech` 命令先匹配本局和当前阵营的 epoch。
列表 ID 必须唯一出现在本局已读目录，再从实时类型数组解析。快捷键从原生
选择首项取类型，复核当前对象表，无选择时不使用旧快照或黑幕拾取。
再次验证类型分类及索引、工厂和侧栏。启用 Ares 时使用可扩展的动态列表，
仅在未加载 Ares 时使用原生 `StripClass::Cameos[75]` 的容量检查。
列表、所选和阵营分别维护。撤销列表来源复用队列退役机制。
另按侧栏每项的种类和索引检测原生建造完成后的列表变化，包含同数量的替换。
按需通过原生 AddCameo 补齐缺项，重新获取列表确认是否成功。临时失败后
从下一次更新开始递增重试间隔。切换对局时清空记录，不复制工厂、队列或进度。

### 单位详情、动态地图科技库和生产监控（7.25.0）

三个页面复用现有游戏主线程调度，不新增修改点，不发送游戏事件，不改变选择、
单位、阵营、科技权限或生产。`Inspection::Observe` 跟踪对局和玩家身份，只有
收到 `inspect` 才采集具体数据。协议、缓存键、失效条件和超时处理见
[架构说明](docs/ARCHITECTURE.md#按需读取协议7250)。

#### 单位详情

`live_inspection.cc` 从 `ObjectClass::CurrentObjects` 读取已选对象，用本次
采样的 `TechnoClass::Array` 和 `TechnoTypeClass::Array` 验证实例与类型。
排除已取消选择、死亡、生命值不为正或处于 Limbo 的对象。总价值累加非负
类型 `Cost`，不含阵营折扣。总计和明细均覆盖有效选择。

`UniqueID` 标识实例，`ID` 标识类型。位置换算为地图格，目标和目的地只解析
能在当前对象表或地图格数组确认的引用，未知引用留空。等级仅对可训练的
非建筑对象读取。普通载员取 `Passengers.NumPassengers`，可驻军建筑单独读
`Occupants.Count` 与 `MaxNumberOccupants`。`Spawned` 仅用作衍生单位标记。

#### 科技库

`tech_catalog.cc` 枚举游戏已合并的 `InfantryTypeClass`、`UnitTypeClass`、
`AircraftTypeClass` 和 `BuildingTypeClass` 数组。不要求阵营科技解锁已开启，
也不把所有 INI 节当成已加载的类型。`Cost`、`Strength`、`TechLevel`、
`BuildLimit` 和 `BuildTimeMultiplier` 取自运行时类型。倍率不是秒数。
`GetOwners()` 按 `HouseTypeClass::Array` 索引解码，`RequiredHouses` 和
`ForbiddenHouses` 按 `CountryIndex` 解码。

只读加载 `ScenarioClass::FileName` 指向的本局地图和 `rulesmo.ini`，不硬编码
`spawnmap.ini` 或地图目录。使用 `CCINIClass::LoadINIFile` 及配对的
`UnloadINIFile`，因此游戏能访问的 MIX 内文件也可参与对照。地图至少有
`[Map]` 或 `[Basic]`，规则至少有 `[BuildingTypes]` 或 `[InfantryTypes]`。
`map_read` 和 `rules_read` 分别表示是否读取成功。某一来源不可读时，不能
根据该来源的空字段断言类型不存在。

| 标记 | 判据 |
| --- | --- |
| `map_listed` | ID 出现在地图对应的 `InfantryTypes`、`VehicleTypes`、`AircraftTypes` 或 `BuildingTypes` 表值中，不要求键连续 |
| `map_defined` | 地图有该 ID 的同名节，不要求列入类型表 |
| `map_owner` | 地图同名节显式包含 `Owner` 键 |
| `rules_defined` | `rulesmo.ini` 有同名节。与地图同名不代表参数一定发生变化 |
| `configured` | 当前阵营静态科技名单收录该 ID，与开关状态无关 |

对照表只从基础规则同名节取 `Cost`、`Strength`、`Owner`、`Prerequisite`。
缺少数值时用 -1，缺少文本时用空串。本局前置优先取地图显式键（包括主动
清空），其次取规则键，最后解码原生 `Prerequisite` 数组。这样能保留 Ares
自定义组名，但不能还原所有扩展条件。前置列表不能替代原生建造判定。

`status` 按内部 ID 精确查找并复核所属类型数组及索引。仅对当前选项调用
`CurrentPlayer->CanBuild(type, false, false)` 判断新订单，1 为可建、0 为
不可建、-1 为暂不可建，-2 表示未知。类型或工厂表无法验证时不调用。
`TechnologyUnlock::Inspect` 分别报告阵营名单、地图归属、所选和列表解锁来源，
以及待退役、侧栏和在产或排队状态。原生判定、侧栏显示和解锁状态
可以不同，查询本身不会触发解锁或刷新侧栏。

#### 生产监控

从 `HouseClass::CurrentPlayer` 读取 `Available_Money()`、`PowerOutput` 与
`PowerDrain`，只列出 `FactoryClass::Array` 中属于该玩家的非空生产项目。
当前产品 `Object` 可能仍在 Limbo。`Production.Value` 按 0 到 54 步换算为
百分比，`Balance` 表示剩余费用。按 `IsDone()`、`IsManual`、`OnHold` 和
`IsSuspended` 等状态展示完成、待放置、暂停或等待，不推算完成时间。
`QueuedObjects` 不含当前产品，仅合并连续相同项，例如 `A,A,B,A` 显示为
`A×2、B、A`。不读 `BuildType::CurrentFactory`，不修改工厂或生产队列。

#### 验证方法

在仓库根目录完成 Win32 Release 构建后运行协议和客户端会话测试。客户端
测试可使用 Node.js 24。

```powershell
.\build\Release\test_json.exe
node --test .\src\frontend\desktop\tests\inspection.test.mjs
```

可选的回环联调使用两个终端。第一个启动
`.\build\Release\test_inspection_server.exe --preview`，第二个在五分钟内运行
`node .\src\frontend\desktop\tests\inspection.test.mjs --preview`。测试服务
监听 `127.0.0.1:36279`，提供 1202 条模拟科技，含 `ABRM` 基础价格 1500、
本局价格 4000 的对照。模拟数据仅验证协议和客户端，不验证真实游戏对象布局。

实机回归应覆盖以下场景。

- 单选、混合框选、超过 128 个对象、清空选择和目标消失，检查明细、总计、
  固定快照及跳转到同一类型 ID。
- 分别核对地图同名覆盖、地图临时类型和规则不可读时的来源标记。切换阵营、
  恢复原阵营、同图重开及断线重连后，不应继续显示上一局或上一阵营的数据。
- 对照侧栏查看空队列、连续和间隔同类项目、手动暂停、缺钱、建筑待放置及
  完成出厂。查询前后比较队列顺序和已有解锁状态。

## 会话规则

后端每次加载时默认启用：

- `BuildEveryWhere`
- `ForceEnableInput`
- `LocalClearShroud`
- `SelectAllUnits`
- `HiddenUnitDisplay`

另外七项默认关闭。桌面客户端允许在游戏尚未启动时预选，连接后应用；游戏进程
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
