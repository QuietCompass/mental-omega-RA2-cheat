# Run using PowerShell 7. Offline, writes to a separate build folder only.
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$GameDirectory,
    [Parameter(Mandatory)][string]$OutputDirectory,
    [string]$CecilPath="$env:ProgramFiles\Microsoft Visual Studio\18\Community\Common7\IDE\CommonExtensions\Microsoft\AnalyzeCodeCoverage\Services\Mono.Cecil.dll"
)
$ErrorActionPreference='Stop'
$bin=Join-Path $GameDirectory 'Resources\Binaries\Windows'
$expected=@{
 'ClientGUI.dll'='803485A6AEFF1899B0BBF239B2B9513B37D152DE6A7A91DEAEB30926B2A49023'
 'MonoGame.Framework.dll'='95F10EEF03DBE6C0F318FDB8930A1CBFCB8E7F5A8AF4C6146DBD5C873B0359A7'
 'Rampastring.XNAUI.dll'='460AC67796E3457609BE67023A9C9354FE0564AE162F878E1B0B4A117A3BD7AE'
}
foreach($file in $expected.Keys){
    if((Get-FileHash -LiteralPath "$bin\$file").Hash -ne $expected[$file]){throw "Different client build $file"}
}
if(Test-Path -LiteralPath $OutputDirectory){throw 'Use a new empty build path'}
$work=(New-Item -Path $OutputDirectory -ItemType Directory).FullName
$csc="$env:windir\Microsoft.NET\Framework\v4.0.30319\csc.exe"
& $csc /nologo /target:library /optimize+ /out:"$work\Ime.dll" /r:"$bin\Rampastring.XNAUI.dll" /r:"$bin\MonoGame.Framework.dll" /r:System.Windows.Forms.dll "$PSScriptRoot\ChatIme.cs"
if ($LASTEXITCODE){throw 'C# compile failed'}
Add-Type -Path $CecilPath
$reader=[Mono.Cecil.ReaderParameters]::new()
$reader.InMemory=$true
$source=[Mono.Cecil.ModuleDefinition]::ReadModule("$work\Ime.dll",$reader)
$gui=[Mono.Cecil.ModuleDefinition]::ReadModule("$bin\ClientGUI.dll",$reader)
try {
    $type=$source.GetType('ClientGUI.ChatIme')
    $chat=$gui.GetType('ClientGUI.XNAChatTextBox')
    if (!$chat -or !$type -or $gui.GetType('ClientGUI.ChatIme') -or $source.Types.Count -ne 2){throw 'Unexpected chat component'}
    # Keep the entire adaptation inside ClientGUI. No runtime helper DLL or launcher.
    foreach($method in $type.Methods){
        if($method.HasBody){$null=$method.Body.Instructions.Count;$null=$method.Body.Variables.Count}
        if($method.IsPInvokeImpl){$null=$method.PInvokeInfo}
    }
    $null=$type.Fields.Count
    $null=$source.Types.Remove($type)
    $gui.Types.Add($type)
    # Import references into the target metadata, retaining internal calls and
    # branches to their original definitions in this one C# class.
    $type.BaseType=$gui.ImportReference($type.BaseType)
    foreach($field in $type.Fields){$field.FieldType=$gui.ImportReference($field.FieldType)}
    $native=[Mono.Cecil.ModuleReference]::new('imm32.dll')
    $gui.ModuleReferences.Add($native)
    foreach($method in $type.Methods){
        $method.ReturnType=$gui.ImportReference($method.ReturnType)
        foreach($p in $method.Parameters){$p.ParameterType=$gui.ImportReference($p.ParameterType)}
        if($method.IsPInvokeImpl){
            if($method.PInvokeInfo.Module.Name -ne $native.Name){throw 'Unexpected native library'}
            $method.PInvokeInfo.Module=$native
        }
        if(!$method.HasBody){continue}
        foreach($v in $method.Body.Variables){$v.VariableType=$gui.ImportReference($v.VariableType)}
        foreach($h in $method.Body.ExceptionHandlers){if($h.CatchType){$h.CatchType=$gui.ImportReference($h.CatchType)}}
        foreach($ins in $method.Body.Instructions){
            $op=$ins.Operand
            if($op -is [Mono.Cecil.MemberReference] -and $op.Module -ne $gui){
                $ins.Operand=$gui.ImportReference($op)
            }
        }
    }
    $ctor=$chat.Methods|Where-Object IsConstructor
    $key=$chat.Methods|Where-Object Name -eq 'HandleKeyPress'
    $attach=$type.Methods|Where-Object Name -eq 'Attach'
    $consume=$type.Methods|Where-Object Name -eq 'Consume'
    if($ctor.Body.Instructions[-1].OpCode.Name -ne 'ret' -or $key.ReturnType.FullName -ne 'System.Boolean'){throw 'Chat API changed'}
    $il=$ctor.Body.GetILProcessor()
    $ret=$ctor.Body.Instructions[-1]
    $il.InsertBefore($ret,$il.Create([Mono.Cecil.Cil.OpCodes]::Ldarg_0))
    $il.InsertBefore($ret,$il.Create([Mono.Cecil.Cil.OpCodes]::Call,$attach))
    $il=$key.Body.GetILProcessor()
    $first=$key.Body.Instructions[0]
    $il.InsertBefore($first,$il.Create([Mono.Cecil.Cil.OpCodes]::Ldarg_0))
    $il.InsertBefore($first,$il.Create([Mono.Cecil.Cil.OpCodes]::Ldarg_1))
    $il.InsertBefore($first,$il.Create([Mono.Cecil.Cil.OpCodes]::Call,$consume))
    $il.InsertBefore($first,$il.Create([Mono.Cecil.Cil.OpCodes]::Brfalse_S,$first))
    $il.InsertBefore($first,$il.Create([Mono.Cecil.Cil.OpCodes]::Ldc_I4_1))
    $il.InsertBefore($first,$il.Create([Mono.Cecil.Cil.OpCodes]::Ret))
    # XNATextBox.Update independently polls held arrows, Backspace and Delete.
    # During composition keep XNAControl.Update (mouse, callbacks and focus)
    # but leave the pre-edit keys to Windows. All other frames run the original.
    $ui=[Mono.Cecil.ModuleDefinition]::ReadModule("$bin\Rampastring.XNAUI.dll",$reader)
    try {
        $controls='Rampastring.XNAUI.XNAControls'
        $controlMethod=$ui.GetType("$controls.XNAControl").Methods | Where-Object Name -eq 'Update'
        $textMethod=$ui.GetType("$controls.XNATextBox").Methods | Where-Object Name -eq 'Update'
        if (!$textMethod -or !$controlMethod -or $chat.Methods.Name -contains 'Update'){throw 'Unexpected Update API'}
        $controlUpdate=$gui.ImportReference($controlMethod)
        $textUpdate=$gui.ImportReference($textMethod)
    } finally { $ui.Dispose() }
    $time=$controlUpdate.Parameters[0].ParameterType
    $update=[Mono.Cecil.MethodDefinition]::new('Update',[Mono.Cecil.MethodAttributes]'Public,Virtual,HideBySig',$gui.TypeSystem.Void)
    $update.Parameters.Add([Mono.Cecil.ParameterDefinition]::new($time))
    $chat.Methods.Add($update)
    $il=$update.Body.GetILProcessor()
    $normal=$il.Create([Mono.Cecil.Cil.OpCodes]::Ldarg_0)
    $il.Emit([Mono.Cecil.Cil.OpCodes]::Ldarg_0)
    $il.Emit([Mono.Cecil.Cil.OpCodes]::Ldc_I4_0)
    $il.Emit([Mono.Cecil.Cil.OpCodes]::Call,$consume)
    $il.Emit([Mono.Cecil.Cil.OpCodes]::Brfalse_S,$normal)
    $il.Emit([Mono.Cecil.Cil.OpCodes]::Ldarg_0)
    $il.Emit([Mono.Cecil.Cil.OpCodes]::Ldarg_1)
    $il.Emit([Mono.Cecil.Cil.OpCodes]::Call,$controlUpdate)
    $il.Emit([Mono.Cecil.Cil.OpCodes]::Ret)
    $il.Append($normal)
    $il.Emit([Mono.Cecil.Cil.OpCodes]::Ldarg_1)
    $il.Emit([Mono.Cecil.Cil.OpCodes]::Call,$textUpdate)
    $il.Emit([Mono.Cecil.Cil.OpCodes]::Ret)
    if ($gui.AssemblyReferences.Name -contains 'Ime'){throw 'Separate runtime library is not supported'}
    $writer=[Mono.Cecil.WriterParameters]::new()
    $writer.DeterministicMvid=$true
    $gui.Write("$work\ClientGUI.dll",$writer)
} finally {
    $gui.Dispose()
    $source.Dispose()
}
$hash=(Get-FileHash -LiteralPath "$work\ClientGUI.dll").Hash
$hash | Set-Content -LiteralPath "$work\ClientGUI.sha256" -Encoding ascii
Copy-Item -LiteralPath "$bin\ClientGUI.dll" -Destination "$work\ClientGUI.original.dll"
Copy-Item -LiteralPath "$PSScriptRoot\Switch.ps1" -Destination $work
$hash
