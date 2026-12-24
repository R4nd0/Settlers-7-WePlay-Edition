param([Parameter(Mandatory=$true)][string]$OutputDirectory,[Parameter(Mandatory=$true)][string]$Payload)
# Lifetime fixture of the scene target table on the runtime of one On12 payload (read only).
$ErrorActionPreference='Stop'
$repository=[IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'));$output=[IO.Path]::GetFullPath($OutputDirectory);$payloadRoot=[IO.Path]::GetFullPath($Payload)
if(!$output.StartsWith((Join-Path $repository 'work')+[IO.Path]::DirectorySeparatorChar,[StringComparison]::OrdinalIgnoreCase) -or (Test-Path -LiteralPath $output)){throw 'Use a fresh directory below work/.'}
$pins=(Get-Content -LiteralPath (Join-Path $payloadRoot 'on12-payload.json') -Raw | ConvertFrom-Json).files
$finder=Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio/Installer/vswhere.exe'
$installation=& $finder -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if(!$installation){throw 'Visual Studio C++ Build Tools are required.'}
$setup=Join-Path $installation 'VC/Auxiliary/Build/vcvarsall.bat';$lines=& $env:ComSpec /d /c "call `"$setup`" x64_x86 >nul && set"
if($LASTEXITCODE){throw 'Cannot initialize the x86 compiler.'}
foreach($line in $lines){$at=$line.IndexOf('=');if($at -gt 0){[Environment]::SetEnvironmentVariable($line.Substring(0,$at),$line.Substring($at+1),'Process')}}
New-Item -ItemType Directory -Path $output | Out-Null
foreach($entry in @(@('dxwrapper-d3d9.dll','d3d9.dll'),@('dxwrapper.dll','dxwrapper.dll'),@('d3d9on12.dll','d3d9on12.dll'))){
    $target=Join-Path $output $entry[1];Copy-Item -LiteralPath (Join-Path $payloadRoot $entry[0]) -Destination $target
    if((Get-FileHash -LiteralPath $target -Algorithm SHA256).Hash.ToLowerInvariant() -ne $pins.($entry[0])){throw 'Payload file does not match its manifest.'}
}
Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'on12_spatial_pass.hlsl') -Destination $output
[IO.File]::WriteAllText((Join-Path $output 'dxwrapper.ini'),"[General]`nRealDllPath=AUTO`nWrapperMode=d3d9`nIncludeProcess=on12_scene_targets_fixture.exe`nDisableLogging=1`n[Plugins]`nLoadPlugins=0`n[Compatibility]`nEnableD3d9Wrapper=1`nD3d9to9Ex=0`nD3d9on12=1`n[d3d9]`nAnisotropicFiltering=0`nAntiAliasing=0`nLimitPerFrameFPS=0`nForceVsyncMode=2`n")
$sources=@('on12_scene_targets_fixture.cpp','on12_scene_targets.cpp','on12_frame_context.cpp','on12_spatial_pass.cpp','on12_temporal.cpp','on12_temporal_camera.cpp','on12_temporal_camera_pass.cpp','on12_temporal_pass.cpp','on12_temporal_graph.cpp','on12_temporal_pipeline.cpp','on12_motion_binding.cpp','on12_reconstruction_session.cpp','on12_reconstruction_resolve.cpp') | ForEach-Object {Join-Path $PSScriptRoot $_}
Push-Location $output
try{
    & cl.exe /nologo /std:c++17 /EHsc /MT /W4 /WX /O2 /fp:strict @sources /Fe:on12_scene_targets_fixture.exe /link d3d12.lib d3dcompiler.lib user32.lib gdi32.lib bcrypt.lib /DYNAMICBASE /NXCOMPAT /Brepro
    if($LASTEXITCODE){throw 'Scene target fixture compile failed.'}
    & .\on12_scene_targets_fixture.exe
    if($LASTEXITCODE){throw 'Scene target fixture failed.'}
}finally{Pop-Location}
