# 开发与发布

## 工具链

- Visual Studio 18 2026，MSVC Win32；
- CMake 3.28 或更新版本；
- Rust stable 和 Node.js（只用于 Tauri CLI）；
- 已准备好的 `deps/out/Release` 与 `deps/YRpp`。

国内网络可以使用：

```powershell
$env:RUSTUP_DIST_SERVER = 'https://rsproxy.cn'
$env:RUSTUP_UPDATE_ROOT = 'https://rsproxy.cn/rustup'
rustup toolchain install stable
```

项目内的 `.cargo/config.toml` 已为 Cargo 依赖使用 rsproxy sparse 索引。

## 日常验证

只改 C++：

```powershell
cmake --build --preset release --parallel
.\build\Release\test_json.exe
.\build\Release\test_inspection_server.exe --test-menu
.\build\Release\test_coast.exe
.\build\Release\test_config.exe .\build\Release
```

只改桌面端：

```powershell
cd .\src\frontend\desktop\src-tauri
cargo fmt -- --check
cargo check
cd ..
npx.cmd --yes '@tauri-apps/cli@2' build
```

完整发布：

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass `
  -File .\scripts\build_release.ps1 `
  -GameDirectories 'D:\Games\Mental Omega', 'D:\Games\Mental Omega safe'
powershell.exe -NoProfile -ExecutionPolicy Bypass `
  -File .\scripts\deploy_mental_omega.ps1 `
  -GameDirectories 'D:\Games\Mental Omega', 'D:\Games\Mental Omega safe'
```

省略 `-GameDirectories` 时，两个脚本会在当前用户的 Documents 目录下自动
查找 `Mental Omega` 和 `Mental Omega safe`。

更新渗透高科技名单：

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass `
  -File .\scripts\generate_mental_omega_stolen_tech.ps1
powershell.exe -NoProfile -ExecutionPolicy Bypass `
  -File .\scripts\generate_mental_omega_config.ps1
```

## 新增或修改功能

1. 先在 `MENTAL_OMEGA.md` 记录地址来源、原始指令、调用约定和联机安全判断；
2. 把地址与预期字节加入 `hook_point.h` 和兼容性脚本；
3. 在 `backend/features` 新建独立模块，多个写入点按事务处理；
4. 在 `FnLabel`、`kFeatureDefinitions` 和 `feature_catalog.js` 添加同一稳定 ID；
5. 运行源码契约检查、单元测试和两个游戏目录的兼容性检查；
6. Release 构建后部署两个目录，记录 DLL/配置 SHA-256；桌面调试构建不部署；
7. 用 Git 提交并创建可回退标签。

不要通过“试一个邻近函数的 `ret`”猜测调用约定。必须确认目标函数的所有真实
出口；黑幕绘制 hook 的历史崩溃就是此类错误的回归样例。

## Git 版本规则

- 每个可部署里程碑使用一次普通提交；
- 通过全部验证并完成双目录部署后再创建 `mo-local-assist-v*` 标签；
- 不提交 `build/`、Rust `target/`、依赖缓存、游戏文件或运行日志；
- 不用历史重写覆盖已测试版本，回退时优先从标签建立新提交。
