# Offline test. Do not launch the network client or send any chat.
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$GameDirectory,
    [Parameter(Mandatory)][string]$BuildDirectory
)
$ErrorActionPreference = 'Stop'
$bin = Join-Path $GameDirectory 'Resources\Binaries\Windows'
$test = (New-Item -ItemType Directory -Path (Join-Path $BuildDirectory ('offline-test-' + [Guid]::NewGuid().ToString('N')))).FullName
Copy-Item -LiteralPath "$BuildDirectory\ClientGUI.dll","$bin\Rampastring.XNAUI.dll",
    "$bin\MonoGame.Framework.dll","$bin\ClientCore.dll","$bin\..\Rampastring.Tools.dll" -Destination $test
Get-ChildItem -LiteralPath $bin -Filter 'SharpDX*.dll' | Copy-Item -Destination $test
$csc = "$env:windir\Microsoft.NET\Framework\v4.0.30319\csc.exe"
& $csc /nologo /codepage:65001 /platform:x86 /target:exe /out:"$test\Check.exe" /r:"$test\ClientGUI.dll" /r:"$test\Rampastring.XNAUI.dll" /r:"$test\MonoGame.Framework.dll" /r:System.Windows.Forms.dll "$PSScriptRoot\TestChatIme.cs"
if ($LASTEXITCODE) { throw 'Test compile failed' }
& "$test\Check.exe"
if ($LASTEXITCODE) { throw 'Chat input test failed' }
