# Mental Omega desktop client

自 7.28.0 起，正常发布只使用[游戏内版](../../../README.md)，不部署此客户端。
仅在调试协议时使用 `build_release.ps1 -BuildDesktop` 并在后端配置
`[ra2_trainer]` 显式设置 `desktop_bridge = true` 后重启游戏。
不要同时注册与游戏内版重复的全局按键。

## 代码结构

- `src/feature_catalog.js`：十四个开关的名称、协议 ID 和默认状态；
- `src/backend_session.js`：连接、重连、预选、批量飞机命令与后端状态同步；
- `src/main.js`：DOM 渲染和用户事件；
- `src/inspection_session.js`：只读查询、切页、超时、断线和对局变化处理；
- `src/inspection_panels.js`、`src/inspection_panels.css`：单位详情、地图科技库和生产监控；
- `src-tauri/src/config.rs`：端口、快捷键和窗口配置；
- `src-tauri/src/hotkeys.rs`：全局快捷键；
- `src-tauri/src/window.rs`：窗口尺寸恢复与保存；
- `src-tauri/src/lib.rs`：应用装配与构建版本查询。

## 验证和构建

```powershell
cd .\src-tauri
cargo fmt -- --check
cargo check
cargo test --lib
cd ..
node tests/inspection.test.mjs
npx.cmd --yes '@tauri-apps/cli@2' build
```

构建结果是
`src-tauri\target\release\ra2_trainer.exe`。部署脚本会把它复制为
`Mental Omega Local Assist.exe`。

可在 EXE 同目录放置 `ra2_trainer.toml` 修改 WebSocket 端口和快捷键。常用功能页
显示十四个开关、敌机返航/运输机投送按钮和实验性阵营选择器。所选解锁需要进入
本局并选择目标，不会因重连或更换对局自动重放。
阵营选择器只在后端枚举到当前对局的 `HouseClass` 后启用，并提供独立的恢复
原阵营按钮。游戏进程断开后，额外选择会被清除，并恢复五个默认开启项。
单位代理控制默认关闭；阵营控制尚未恢复时，界面会提示两种控制方式独立叠加。
飞机按钮只在后端确认进入有效对局后启用，并显示匹配及成功排队数量。
窗口底部显示当前构建版本；CMake、Cargo 和 Tauri 配置中的产品版本由源码契约
检查保证一致。

## 窗口与快捷键

默认使用系统缩放。普通窗口的实际像素尺寸保存在 `ra2_trainer_runtime.toml`。
小窗使用 340 × 420 逻辑像素，不覆盖原窗口大小；置顶独立开关，均不跨重启。
在客户端按 Ctrl + 1～4 切换页面，搜索框和下拉框拥有焦点时不截获按键。

- Ctrl + Alt + U：连接支持的后端时请求一次选择快照，切到单位详情但不主动
  聚焦窗口。成功选到单位时显示固定帧号；选择“恢复实时”可跟随新选择。
- Ctrl + Alt + 空格：呼出客户端，客户端已有焦点时最小化。独占全屏时也可用
  Alt + Tab 切换，置顶不保证覆盖独占全屏。

游戏内面板从 7.27.0 开始独立于桌面窗口。Insert 切换面板，Alt + U 逐次追加游戏中
首个选中单位的解锁。它不读取固定快照。科技库的“解锁建造”按当前行 ID 添加，
只在“列表已解锁”中统计这一来源。旧版 DLL 不支持这些独立操作。

常用功能页显示后端提供的快捷键。需改成 Home 时，编辑游戏目录中已有的
`ra2_trainer_backend.toml` 的同名段，保留其他设置和科技名单，然后重启游戏：

```toml
[ra2_trainer]
port = 35271
overlay_key = "Home" # 默认 "Insert"，空字符串停用
unlock_selection_shortcut = true # false 只停用新增的 Alt+U
```

桌面端 `ra2_trainer.toml` 的 `window_shortcuts = false` 只关闭桌面端全局
呼出和快照。旧客户端可能占用 Insert 或 Alt + U，更新后请先关闭旧客户端。
