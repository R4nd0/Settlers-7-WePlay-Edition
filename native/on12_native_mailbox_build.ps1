param([Parameter(Mandatory=$true)][string]$OutputDirectory)
$ErrorActionPreference='Stop'
$repository=[IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'));$output=[IO.Path]::GetFullPath($OutputDirectory)
if(!$output.StartsWith((Join-Path $repository 'work')+[IO.Path]::DirectorySeparatorChar,[StringComparison]::OrdinalIgnoreCase) -or (Test-Path -LiteralPath $output)){throw 'Use a fresh mailbox build below work/.'}
$finder=Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio/Installer/vswhere.exe'
$installation=& $finder -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if(!$installation){throw 'Visual Studio C++ Build Tools are required.'}
$setup=Join-Path $installation 'VC/Auxiliary/Build/vcvarsall.bat';$lines=& $env:ComSpec /d /c "call `"$setup`" x64_x86 >nul && set"
if($LASTEXITCODE){throw 'Cannot initialize the x86 compiler.'}
foreach($line in $lines){$at=$line.IndexOf('=');if($at -gt 0){[Environment]::SetEnvironmentVariable($line.Substring(0,$at),$line.Substring($at+1),'Process')}}
New-Item -ItemType Directory -Path $output | Out-Null
$names=@('on12_native_mailbox.h','on12_buffer_version.h','on12_instance_contents.h','on12_alpha_history_state.h','on12_native_mailbox.cpp','on12_native_mailbox_fixture.cpp','water_on12_identity.h','on12_native_motion_packet.h','on12_pose_history.h','on12_motion_assets.h');$files=@{}
$names+='on12_alpha_history_policy.h'
$names+='on12_pose_bindings.h'
$names+=@('on12_alpha_dependencies.h','on12_colour_motion_policy.h','on12_native_colour_packet.h')
foreach($name in $names){Copy-Item -LiteralPath (Join-Path $PSScriptRoot $name) -Destination $output;$files[$name]=(Get-FileHash -LiteralPath (Join-Path $PSScriptRoot $name) -Algorithm SHA256).Hash.ToLowerInvariant()}
Push-Location $output
try {
    & cl.exe /nologo /std:c++17 /EHsc /MT /W4 /WX /O2 /DS7_NATIVE_MAILBOX_CPU_FIXTURE on12_native_mailbox.cpp on12_native_mailbox_fixture.cpp /Fe:on12_native_mailbox_fixture.exe /link bcrypt.lib /DYNAMICBASE /NXCOMPAT /Brepro
    if($LASTEXITCODE){throw 'Native mailbox CPU fixture compile failed.'}
    $result=& .\on12_native_mailbox_fixture.exe
    if($LASTEXITCODE){throw 'Native mailbox CPU fixture failed.'}
    $result | Set-Content -LiteralPath 'result.private.json' -Encoding utf8
    foreach($name in $names){if((Get-FileHash -LiteralPath (Join-Path $PSScriptRoot $name) -Algorithm SHA256).Hash.ToLowerInvariant() -ne $files[$name]){throw 'Mailbox source changed during compilation.'}}
    $files['on12_native_mailbox_fixture.exe']=(Get-FileHash -LiteralPath 'on12_native_mailbox_fixture.exe' -Algorithm SHA256).Hash.ToLowerInvariant()
    $manifest=@{format='s7-on12-native-mailbox-build-v1';build_sha256=(Get-FileHash -LiteralPath $PSCommandPath -Algorithm SHA256).Hash.ToLowerInvariant();files=$files;cpu_only=$true}
    $manifest | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath 'on12-native-mailbox-build.json' -Encoding utf8
    $result
}finally{Pop-Location}
