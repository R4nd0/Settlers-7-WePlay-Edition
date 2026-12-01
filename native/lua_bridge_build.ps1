param([Parameter(Mandatory=$true)][string]$OutputDirectory)
# Builds the laboratory Lua bridge (x86) and its synthetic fixture, then runs
# the fixture. Nothing is injected or launched.
$ErrorActionPreference='Stop'
$repository=[IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$output=[IO.Path]::GetFullPath($OutputDirectory)
if (!$output.StartsWith((Join-Path $repository 'work')+[IO.Path]::DirectorySeparatorChar,[StringComparison]::OrdinalIgnoreCase) -or (Test-Path -LiteralPath $output)) {throw 'Use a fresh directory below work/.'}
$finder=Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio/Installer/vswhere.exe'
$installation=& $finder -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (!$installation) {throw 'Visual Studio C++ Build Tools are required.'}
$setup=Join-Path $installation 'VC/Auxiliary/Build/vcvarsall.bat'
$lines=& $env:ComSpec /d /c "call `"$setup`" x64_x86 >nul && set"
if ($LASTEXITCODE) {throw 'Cannot initialize the x86 compiler.'}
foreach ($line in $lines) {$at=$line.IndexOf('=');if($at -gt 0){[Environment]::SetEnvironmentVariable($line.Substring(0,$at),$line.Substring($at+1),'Process')}}
New-Item -ItemType Directory -Path $output | Out-Null
$files=@{}
foreach ($name in @('lua_bridge_core.h','lua_bridge_lab.cpp','lua_bridge_fixture.cpp')) {
    Copy-Item -LiteralPath (Join-Path $PSScriptRoot $name) -Destination $output
    $files[$name]=(Get-FileHash -LiteralPath (Join-Path $output $name) -Algorithm SHA256).Hash.ToLowerInvariant()
}
Push-Location $output
try {
    $common=@('/nologo','/std:c++17','/EHsc','/MT','/W4','/WX','/O2','/D_CRT_SECURE_NO_WARNINGS')
    & cl.exe @common lua_bridge_fixture.cpp /Fe:lua_bridge_fixture.exe
    if ($LASTEXITCODE) {throw 'Fixture build failed.'}
    & cl.exe @common /LD lua_bridge_lab.cpp /Fe:WePlayLuaBridgeLab.dll /link user32.lib /DYNAMICBASE /NXCOMPAT
    if ($LASTEXITCODE) {throw 'Bridge build failed.'}
    & .\lua_bridge_fixture.exe
    if ($LASTEXITCODE) {throw 'Lua bridge fixture failed.'}
    $files['WePlayLuaBridgeLab.dll']=(Get-FileHash -LiteralPath 'WePlayLuaBridgeLab.dll' -Algorithm SHA256).Hash.ToLowerInvariant()
    [ordered]@{format='s7-lua-bridge-build-v1'; files=$files} | ConvertTo-Json | Set-Content -LiteralPath 'lua-bridge-build.json' -Encoding utf8
} finally { Pop-Location }
Write-Output "Built laboratory Lua bridge in $output"
