# Mental Omega desktop client

这是独立的 Tauri 桌面客户端。它直接连接后端的本机 WebSocket，不依赖 DLL
提供网页。

## 代码结构

- `src/feature_catalog.js`：十一个开关的名称、协议 ID 和默认状态；
- `src/backend_session.js`：连接、重连、预选、批量飞机命令与后端状态同步；
- `src/main.js`：DOM 渲染和用户事件；
- `src-tauri/src/config.rs`：端口、快捷键和窗口配置；
- `src-tauri/src/hotkeys.rs`：全局快捷键；
- `src-tauri/src/window.rs`：窗口尺寸恢复与保存；
- `src-tauri/src/lib.rs`：应用装配与构建版本查询。

## 验证和构建

```powershell
cd .\src-tauri
cargo fmt -- --check
cargo check
cd ..
npx.cmd --yes '@tauri-apps/cli@2' build
```

构建结果是
`src-tauri\target\release\ra2_trainer.exe`。部署脚本会把它复制为
`Mental Omega Local Assist.exe`。

可在 EXE 同目录放置 `ra2_trainer.toml` 修改 WebSocket 端口和快捷键。客户端
始终显示十一个开关、敌军飞机返航按钮和实验性阵营选择器；游戏未启动时可以预选开关，连接后应用。
阵营选择器只在后端枚举到当前对局的 `HouseClass` 后启用，并提供独立的恢复
原阵营按钮。游戏进程断开后，额外选择会被清除，并恢复四个默认开启项。
单位代理控制默认关闭；阵营控制尚未恢复时，界面会提示两种控制方式独立叠加。
飞机按钮只在后端确认进入有效对局后启用，并显示匹配及成功排队数量。
窗口底部显示当前构建版本；CMake、Cargo 和 Tauri 配置中的产品版本由源码契约
检查保证一致。
