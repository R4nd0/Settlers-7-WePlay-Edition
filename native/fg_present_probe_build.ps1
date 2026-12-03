param([Parameter(Mandatory=$true)][string]$OutputDirectory)
# Builds the cross-process present probe: an x86 window owner (stands in for
# the 32-bit game) and an x64 D3D12 presenter (stands in for the SDK worker).
$ErrorActionPreference='Stop';$repository=[IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'));$output=[IO.Path]::GetFullPath($OutputDirectory)
if(!$output.StartsWith((Join-Path $repository 'work')+[IO.Path]::DirectorySeparatorChar,[StringComparison]::OrdinalIgnoreCase) -or (Test-Path -LiteralPath $output)){throw 'Use a fresh probe build below work/.'}
$finder=Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio/Installer/vswhere.exe';$installation=& $finder -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if(!$installation){throw 'Visual Studio C++ Build Tools are required.'}
$setup=Join-Path $installation 'VC/Auxiliary/Build/vcvarsall.bat'
New-Item -ItemType Directory -Path $output | Out-Null
foreach($pair in @(@('x64_x86','fg_present_probe_window.cpp'),@('x64_x86','fg_present_probe_d3d9.cpp'),@('amd64','fg_present_probe.cpp'))){
    $source=Join-Path $PSScriptRoot $pair[1];$exe=Join-Path $output ([IO.Path]::ChangeExtension($pair[1],'.exe'))
    & $env:ComSpec /d /c "call `"$setup`" $($pair[0]) >nul && cl.exe /nologo /std:c++17 /EHsc /MT /W4 /WX /O2 `"$source`" /Fo`"$output\\`" /Fe`"$exe`" /link /DYNAMICBASE /NXCOMPAT"
    if($LASTEXITCODE){throw "Compilation failed: $($pair[1])"}
}
# Frame-generation swap chain probe (x64, optional): needs the pinned FSR SDK
# build and the pinned frame-generation download (reconstruction_sdk --fetch-amd-fg).
if($env:FG_PROBE_FSR_BUILD -and $env:FG_PROBE_FG_SDK){
    $include=Join-Path $output 'include/Kits/FidelityFX';New-Item -ItemType Directory -Path $include | Out-Null
    Copy-Item -Recurse -LiteralPath (Join-Path $env:FG_PROBE_FSR_BUILD 'sdk/Kits/FidelityFX/api') -Destination $include
    Copy-Item -Recurse -LiteralPath (Join-Path $env:FG_PROBE_FG_SDK 'Kits/FidelityFX/framegeneration') -Destination $include
    foreach($dll in @((Join-Path $env:FG_PROBE_FSR_BUILD 'sdk/Kits/FidelityFX/signedbin/amd_fidelityfx_loader_dx12.dll'),(Join-Path $env:FG_PROBE_FG_SDK 'Kits/FidelityFX/signedbin/amd_fidelityfx_framegeneration_dx12.dll'))){Copy-Item -LiteralPath $dll -Destination $output}
    $source=Join-Path $PSScriptRoot 'fg_swapchain_probe.cpp';$exe=Join-Path $output 'fg_swapchain_probe.exe'
    & $env:ComSpec /d /c "call `"$setup`" amd64 >nul && cl.exe /nologo /std:c++17 /EHsc /MT /W4 /WX /O2 /I`"$include`" `"$source`" /Fo`"$output\\`" /Fe`"$exe`" /link /DYNAMICBASE /NXCOMPAT"
    if($LASTEXITCODE){throw 'Compilation failed: fg_swapchain_probe.cpp'}
}
