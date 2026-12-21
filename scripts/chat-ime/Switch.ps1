# Only replace the local Windows chat component. Both files travel with the
# offline build; never overwrite an updated or otherwise unknown client DLL.
[CmdletBinding()]
param(
    [switch]$Restore,
    [string]$BuildDirectory,
    [string[]]$GameDirectories = @(
        (Join-Path ([Environment]::GetFolderPath('MyDocuments')) 'Mental Omega'),
        (Join-Path ([Environment]::GetFolderPath('MyDocuments')) 'Mental Omega safe')
    )
)
$ErrorActionPreference = 'Stop'
if ([string]::IsNullOrWhiteSpace($BuildDirectory)) { $BuildDirectory = $PSScriptRoot }
$stock = '803485A6AEFF1899B0BBF239B2B9513B37D152DE6A7A91DEAEB30926B2A49023'
$adapted = (Get-Content -Raw -LiteralPath "$BuildDirectory\ClientGUI.sha256").Trim()
if ($adapted -notmatch '^[0-9A-F]{64}$' -or $stock -eq $adapted) { throw 'Invalid build hash' }
$original = Join-Path $BuildDirectory 'ClientGUI.original.dll'
$update = Join-Path $BuildDirectory 'ClientGUI.dll'
function Assert-ChatHash([string]$Path, [string]$Hash) {
    if ((Get-FileHash -LiteralPath $Path -Algorithm SHA256).Hash -ne $Hash) {
        throw "Unexpected file version: $Path"
    }
}
Assert-ChatHash $original $stock
Assert-ChatHash $update $adapted
if ($Restore) {
    $from = $adapted; $to = $stock; $source = $original; $undo = $update
} else {
    $from = $stock; $to = $adapted; $source = $update; $undo = $original
}
$paths = foreach ($dir in $GameDirectories) {
    $bin = Join-Path $dir 'Resources\Binaries\Windows'
    if (!$Restore) {
        Assert-ChatHash "$dir\Resources\clientdx.exe" 'D83BE15AA37067CF9DDDD1107C6FF2CD322622A9BA9F3610785279C91467C3BA'
        Assert-ChatHash "$bin\Rampastring.XNAUI.dll" '460AC67796E3457609BE67023A9C9354FE0564AE162F878E1B0B4A117A3BD7AE'
        Assert-ChatHash "$bin\MonoGame.Framework.dll" '95F10EEF03DBE6C0F318FDB8930A1CBFCB8E7F5A8AF4C6146DBD5C873B0359A7'
    }
    $path = (Get-Item -LiteralPath "$bin\ClientGUI.dll").FullName
    if ((Get-FileHash -LiteralPath $path).Hash -ne $to) {
        Assert-ChatHash $path $from
        $path
    }
}
function Set-ChatComponent([string]$Path, [string]$File, [string]$Before, [string]$After) {
    $stage = "$Path.$([Guid]::NewGuid().ToString('N')).tmp"
    [IO.File]::Copy($File, $stage, $false)
    try {
        Assert-ChatHash $stage $After
        Assert-ChatHash $Path $Before
        [IO.File]::Replace($stage, $Path, [NullString]::Value)
    } finally {
        if (Test-Path -LiteralPath $stage) { Remove-Item -LiteralPath $stage }
    }
}
$done = @()
try {
    foreach ($path in ($paths | Sort-Object -Unique)) {
        Set-ChatComponent $path $source $from $to
        $done += $path
        Assert-ChatHash $path $to
    }
} catch {
    foreach ($p in $done) {
        try {
            Set-ChatComponent $p $undo $to $from
            Assert-ChatHash $p $from
        } catch { Write-Warning "Check $p after failed rollback: $_" }
    }
    throw
}
foreach ($dir in $GameDirectories) {
    $path = Join-Path $dir 'Resources\Binaries\Windows\ClientGUI.dll'
    Assert-ChatHash $path $to
    "$to  $path"
}
