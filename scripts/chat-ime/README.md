# MO 大厅和房间中文输入（试用）

适用于 Mental Omega 3.3.6 的 Windows DirectX 客户端 `Resources\clientdx.exe`。大厅、联机房间与局域网大厅共用 `XNAChatTextBox`。这个适配只改变 Windows 版本的聊天框，本机不需要额外启动器。对局内聊天、其他输入框、OpenGL 和 XNA 客户端保持原样。

## 使用

彻底退出 MO 客户端后重新打开。点击聊天框，用 Win+空格切换到中文输入法，确认处于中文模式，输入拼音后用空格或数字选词。回车用于确认正在组合的文字时，先松开按键。确认输入框中的内容后，再按一次回车发送。英文输入、粘贴和聊天历史保留原有逻辑。

建议先在不发消息的情况下试打中文，检查候选框位置、中文标点、退格和切换房间后焦点。是否能显示特定字符取决于客户端字体。分辨率、窗口缩放和不同的输入法可能影响候选框位置。

## 构建与测试

使用 PowerShell 7、.NET Framework 4 的 C# 编译器和 Mono.Cecil 0.11.5。默认从 Visual Studio 18 Community 读取 Cecil，也可以使用 `-CecilPath` 指定本地路径。请从原版客户端生成，保留整个输出目录用于回退。以下命令在仓库根目录运行，游戏目录和输出目录可按需替换。

```powershell
$game = Join-Path ([Environment]::GetFolderPath('MyDocuments')) 'Mental Omega'
$out = Join-Path $PWD 'build\chat-ime-1'
.\scripts\chat-ime\Build.ps1 -GameDirectory $game -OutputDirectory $out
.\scripts\chat-ime\Test.ps1 -GameDirectory $game -BuildDirectory $out
```

测试在不可见的本地窗体上加载实际的 MonoGame 和聊天框组件，用测试字体和模拟上屏文字检查输入、选词、输入长度、焦点切换和释放。不会启动联机客户端或连接房间。离线测试无法覆盖真实输入法候选框或联机环境。

## 安装与回退

先备份游戏目录。退出客户端后运行以下命令安装到指定目录。

```powershell
& "$out\Switch.ps1" -GameDirectories @($game)
```

恢复该目录的原版聊天组件时运行以下命令。

```powershell
& "$out\Switch.ps1" -GameDirectories @($game) -Restore
```

省略 `-GameDirectories` 会同时操作文档下的 `Mental Omega` 和 `Mental Omega safe`。脚本先检查两边的文件版本，再逐份更换 `Resources\Binaries\Windows\ClientGUI.dll`，失败时尝试回退已替换的文件。重复执行同一操作会跳过目标版本。构建目录中的 `ClientGUI.original.dll` 为原版备份，请与适配 DLL、哈希及切换脚本一起保留。游戏更新可能覆盖本地适配，遇到未知版本时脚本会停止。客户端更新器、版本清单和联网校验均保持原样。

## 实现范围

- 聊天框获得焦点时在原窗体上接收 Windows 输入法消息。若没有输入上下文，临时恢复默认上下文。失焦时解除绑定。
- 依据聊天框、光标和窗口缩放定位候选区。组合结束后只把已确认的字符交给原字符输入流程，沿用字形检查和长度限制，不需要读写剪贴板。
- 输入法组合期间，聊天框暂缓处理回车、历史记录及长按删除和移动按键。没有组合输入时沿用客户端原有逻辑。
- 适配脚本在离线副本上构建，运行时无需 Cecil 或辅助进程。仅发布适配源码，请从本人安装的客户端生成本地组件。
