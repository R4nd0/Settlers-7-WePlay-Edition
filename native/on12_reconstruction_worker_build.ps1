param([Parameter(Mandatory=$true)][string]$OutputDirectory,[Parameter(Mandatory=$true)][string]$ResolveBuild,[Parameter(Mandatory=$true)][string]$FsrBuild,[Parameter(Mandatory=$true)][string]$DlssBuild,[Parameter(Mandatory=$true)][string]$FgSdk,[ValidateSet('producer','worker')][string]$Role='worker')
$ErrorActionPreference='Stop';$repository=[IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'));$output=[IO.Path]::GetFullPath($OutputDirectory);$resolve=[IO.Path]::GetFullPath($ResolveBuild);$fsr=[IO.Path]::GetFullPath($FsrBuild)
$dlss=[IO.Path]::GetFullPath($DlssBuild);$fg=[IO.Path]::GetFullPath($FgSdk)
if(!$output.StartsWith((Join-Path $repository 'work')+[IO.Path]::DirectorySeparatorChar,[StringComparison]::OrdinalIgnoreCase) -or (Test-Path -LiteralPath $output)){throw 'Use a fresh SDK worker build below work/.'}
& python -m tools.graphics_lab.on12_reconstruction_resolve --build $resolve
if($LASTEXITCODE){throw 'The scene preparation/composition dependency is not verified.'}
& python -m tools.graphics_lab.on12_fsr --build $fsr
if($LASTEXITCODE){throw 'The official FSR dependency is not verified.'}
& python -m tools.graphics_lab.on12_dlss --build $dlss
if($LASTEXITCODE){throw 'The official DLSS dependency is not verified.'}
& python -m tools.graphics_lab.reconstruction_sdk --verify-amd-fg $fg
if($LASTEXITCODE){throw 'The official frame generation dependency is not verified.'}
$finder=Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio/Installer/vswhere.exe';$installation=& $finder -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if(!$installation){throw 'Visual Studio C++ Build Tools are required.'}
$setup=Join-Path $installation 'VC/Auxiliary/Build/vcvarsall.bat';$target=if($Role -eq 'worker'){'amd64'}else{'x64_x86'};$architecture=if($Role -eq 'worker'){'x64'}else{'x86'}
$lines=& $env:ComSpec /d /c "call `"$setup`" $target >nul && set"
if($LASTEXITCODE){throw 'Cannot initialize the compiler.'}
foreach($line in $lines){$at=$line.IndexOf('=');if($at -gt 0){[Environment]::SetEnvironmentVariable($line.Substring(0,$at),$line.Substring($at+1),'Process')}}
$names=@('on12_reconstruction_protocol.h','on12_reconstruction_worker_protocol.h','on12_reconstruction_link.h','on12_reconstruction_worker_fixture.cpp',
    'on12_reconstruction_depth.h','on12_reconstruction_depth_pass.h','on12_reconstruction_depth_cases.h','on12_reconstruction_transport_gpu.h',
    'on12_reconstruction_resolve.h','on12_reconstruction_resolve.cpp','on12_spatial_pass.h','on12_spatial_pass.cpp',
    'on12_reconstruction_backend.h','on12_fsr_parameters.h','on12_fsr_selection.h','on12_fsr_rest.h','on12_fsr_rest.hlsl','on12_fsr_still.h','on12_fsr_still.hlsl','on12_fsr_device.h','on12_fsr_backend.h','on12_fsr_backend.cpp','on12_reconstruction_worker.cpp','on12_temporal.h','on12_temporal.cpp','on12_temporal_camera.h','on12_temporal_camera.cpp','on12_reconstruction_client_gpu.cpp')
$names+=@('on12_dlss_backend.h','on12_dlss_backend.cpp','on12_dlss_generation.h','on12_dlss_generation.cpp','on12_dlss_generation_gpu.cpp','on12_dlss_parameters.h','on12_reconstruction_provider.h','on12_reconstruction_provider.cpp')
$names+=@('on12_frame_generation.h','on12_frame_generation.cpp','on12_frame_generation_movers.h','on12_frame_generation_movers.hlsl','on12_frame_generation_movers_fixture.cpp','on12_frame_generation_wire.h','on12_frame_pacing_policy.h','on12_frame_generation_camera.h','on12_frame_generation_camera_fixture.cpp','remaster_frame_contract.h')
$names+=@('on12_remaster_passes.h','on12_remaster_worker.h','remaster_graph.h','remaster_graph.cpp','remaster_effects.h','remaster_effects.cpp','remaster_common.hlsli','remaster_ao.hlsl','remaster_look.hlsl')
New-Item -ItemType Directory -Path $output | Out-Null;$files=@{}
foreach($name in $names){Copy-Item -LiteralPath (Join-Path $PSScriptRoot $name) -Destination $output;$files[$name]=(Get-FileHash -LiteralPath (Join-Path $PSScriptRoot $name) -Algorithm SHA256).Hash.ToLowerInvariant()}
foreach($name in @('resolve-vs.bin','prepare-ps.bin','compose-ps.bin','spatial-vs.bin','spatial-ps.bin')){Copy-Item -LiteralPath (Join-Path $resolve $name) -Destination $output;$files[$name]=(Get-FileHash -LiteralPath (Join-Path $resolve $name) -Algorithm SHA256).Hash.ToLowerInvariant()}
$resolveHash=(Get-FileHash -LiteralPath (Join-Path $resolve 'on12-reconstruction-resolve-build.json') -Algorithm SHA256).Hash.ToLowerInvariant();$fsrHash=(Get-FileHash -LiteralPath (Join-Path $fsr 'on12-fsr-build.json') -Algorithm SHA256).Hash.ToLowerInvariant()
$dlssHash=(Get-FileHash -LiteralPath (Join-Path $dlss 'on12-dlss-build.json') -Algorithm SHA256).Hash.ToLowerInvariant()
$fgHash=(Get-FileHash -LiteralPath (Join-Path $fg 'reconstruction-amd-fg-sdk.private.json') -Algorithm SHA256).Hash.ToLowerInvariant()
$fsrManifest=Get-Content -LiteralPath (Join-Path $fsr 'on12-fsr-build.json') -Raw | ConvertFrom-Json
if($Role -eq 'worker'){foreach($name in @('amd_fidelityfx_loader_dx12.dll','amd_fidelityfx_upscaler_dx12.dll')){Copy-Item -LiteralPath (Join-Path $fsr ('sdk/Kits/FidelityFX/signedbin/'+$name)) -Destination $output;$files[$name]=(Get-FileHash -LiteralPath (Join-Path $output $name) -Algorithm SHA256).Hash.ToLowerInvariant()}
    Copy-Item -LiteralPath (Join-Path $fsr 'sdk/Kits/FidelityFX/docs/license.md') -Destination (Join-Path $output 'AMD-FSR-LICENSE.txt');$files['AMD-FSR-LICENSE.txt']=(Get-FileHash -LiteralPath (Join-Path $output 'AMD-FSR-LICENSE.txt') -Algorithm SHA256).Hash.ToLowerInvariant()}
if($Role -eq 'worker'){
    Copy-Item -LiteralPath (Join-Path $fg 'Kits/FidelityFX/signedbin/amd_fidelityfx_framegeneration_dx12.dll') -Destination $output;$files['amd_fidelityfx_framegeneration_dx12.dll']=(Get-FileHash -LiteralPath (Join-Path $output 'amd_fidelityfx_framegeneration_dx12.dll') -Algorithm SHA256).Hash.ToLowerInvariant()
    Copy-Item -LiteralPath (Join-Path $dlss 'sdk/lib/Windows_x86_64/rel/nvngx_dlss.dll') -Destination $output;$files['nvngx_dlss.dll']=(Get-FileHash -LiteralPath (Join-Path $output 'nvngx_dlss.dll') -Algorithm SHA256).Hash.ToLowerInvariant()
    Copy-Item -LiteralPath (Join-Path $dlss 'sdk/lib/Windows_x86_64/rel/nvngx_dlssg.dll') -Destination $output;$files['nvngx_dlssg.dll']=(Get-FileHash -LiteralPath (Join-Path $output 'nvngx_dlssg.dll') -Algorithm SHA256).Hash.ToLowerInvariant()
    Copy-Item -LiteralPath (Join-Path $dlss 'sdk/LICENSE.txt') -Destination (Join-Path $output 'NVIDIA-DLSS-LICENSE.txt');$files['NVIDIA-DLSS-LICENSE.txt']=(Get-FileHash -LiteralPath (Join-Path $output 'NVIDIA-DLSS-LICENSE.txt') -Algorithm SHA256).Hash.ToLowerInvariant()}
$include='/I'+(Join-Path $fsr 'sdk/Kits/FidelityFX');$fgInclude=Join-Path $output 'fg-include/Kits/FidelityFX';$program=if($Role -eq 'worker'){'on12_reconstruction_worker.exe'}else{'on12_reconstruction_client_gpu.exe'}
$dlssInclude='/I'+(Join-Path $dlss 'sdk/include');$dlssLibrary=Join-Path $dlss 'sdk/lib/Windows_x86_64/x64/nvsdk_ngx_s.lib'
Push-Location $output
try {
    & cl.exe /nologo /std:c++17 /EHsc /MT /W4 /WX /O2 on12_reconstruction_worker_fixture.cpp /Fe:on12_reconstruction_worker_fixture.exe /link /DYNAMICBASE /NXCOMPAT /Brepro
    if($LASTEXITCODE){throw 'SDK worker ABI fixture compilation failed.'}
    $result=& .\on12_reconstruction_worker_fixture.exe
    if($LASTEXITCODE){throw 'SDK worker ABI/timeline validation failed.'}
    $result | Set-Content -LiteralPath 'cpu-result.private.json' -Encoding utf8;$result
    if($Role -eq 'worker'){
        & cl.exe /nologo /std:c++17 /EHsc /MT /W4 /WX /O2 on12_frame_generation_camera_fixture.cpp /Fe:on12_frame_generation_camera_fixture.exe /link /DYNAMICBASE /NXCOMPAT /Brepro
        if($LASTEXITCODE){throw 'Frame generation camera fixture compilation failed.'}
        & .\on12_frame_generation_camera_fixture.exe
        if($LASTEXITCODE){throw 'Frame generation camera basis validation failed.'}
        # The frame generation headers include ../../api relative to their kit, so merge both into one tree.
        & (Join-Path $PSScriptRoot 'on12_remaster_shaders.ps1') -Directory $output
        & fxc.exe /nologo /T cs_5_0 /O3 /WX /E Rest /Vn g_Rest /Fh on12_fsr_rest.shader.h on12_fsr_rest.hlsl | Out-Null
        if($LASTEXITCODE){throw 'FSR rest shader compilation failed.'}
        foreach($pass in @(@('Change','on12_fsr_still_change.shader.h'),@('Still','on12_fsr_still.shader.h'))){& fxc.exe /nologo /T cs_5_0 /O3 /WX /E $pass[0] /Vn ('g_'+$pass[0]) /Fh $pass[1] on12_fsr_still.hlsl | Out-Null
            if($LASTEXITCODE){throw 'FSR still view shader compilation failed.'}}
        foreach($pass in @('Shrink','Search','Choose')){& fxc.exe /nologo /T cs_5_0 /O3 /WX /E $pass /Vn ('g_'+$pass) /Fh ('on12_frame_generation_'+$pass.ToLowerInvariant()+'.shader.h') on12_frame_generation_movers.hlsl | Out-Null
            if($LASTEXITCODE){throw 'Mover motion shader compilation failed.'}}
        & cl.exe /nologo /std:c++17 /EHsc /MT /W4 /WX /O2 on12_frame_generation_movers_fixture.cpp /Fe:on12_frame_generation_movers_fixture.exe /link d3d12.lib dxgi.lib advapi32.lib /DYNAMICBASE /NXCOMPAT /Brepro
        if($LASTEXITCODE){throw 'Mover motion fixture compilation failed.'}
        & .\on12_frame_generation_movers_fixture.exe | Out-Host
        if($LASTEXITCODE){throw 'Mover motion fixture failed.'}
        New-Item -ItemType Directory -Path $fgInclude | Out-Null;Copy-Item -Recurse -LiteralPath (Join-Path $fsr 'sdk/Kits/FidelityFX/api') -Destination $fgInclude;Copy-Item -Recurse -LiteralPath (Join-Path $fsr 'sdk/Kits/FidelityFX/upscalers') -Destination $fgInclude;Copy-Item -Recurse -LiteralPath (Join-Path $fg 'Kits/FidelityFX/framegeneration') -Destination $fgInclude
        & cl.exe /nologo /std:c++17 /EHsc /MT /W4 /WX /O2 /fp:strict ('/I'+$fgInclude) $include $dlssInclude on12_fsr_backend.cpp on12_dlss_backend.cpp on12_dlss_generation.cpp on12_reconstruction_provider.cpp on12_frame_generation.cpp remaster_graph.cpp remaster_effects.cpp on12_temporal.cpp on12_temporal_camera.cpp on12_reconstruction_worker.cpp /Fe:on12_reconstruction_worker.exe /link $dlssLibrary d3d12.lib dxgi.lib user32.lib advapi32.lib shell32.lib shlwapi.lib version.lib /DYNAMICBASE /NXCOMPAT /Brepro
        if($LASTEXITCODE){throw 'SDK worker compilation failed.'}
        # Needs an RTX 40 or newer, so it is only built here: on12_dlss_generation_gpu.exe <adapter-luid> [bitmap-directory|window|fail]
        & cl.exe /nologo /std:c++17 /EHsc /MT /W4 /WX /O2 ('/I'+$fgInclude) $include $dlssInclude on12_dlss_backend.cpp on12_dlss_generation.cpp on12_frame_generation.cpp on12_dlss_generation_gpu.cpp /Fe:on12_dlss_generation_gpu.exe /link $dlssLibrary d3d12.lib dxgi.lib user32.lib advapi32.lib shell32.lib shlwapi.lib version.lib /DYNAMICBASE /NXCOMPAT /Brepro
    }else{
        & cl.exe /nologo /std:c++17 /EHsc /MT /W4 /WX /O2 /fp:strict on12_reconstruction_resolve.cpp on12_spatial_pass.cpp on12_reconstruction_client_gpu.cpp /Fe:on12_reconstruction_client_gpu.exe /link d3d12.lib dxgi.lib /DYNAMICBASE /NXCOMPAT /Brepro
    }
    if($LASTEXITCODE){throw 'SDK worker/client compilation failed.'}
    foreach($name in $names){if((Get-FileHash -LiteralPath (Join-Path $PSScriptRoot $name) -Algorithm SHA256).Hash.ToLowerInvariant() -ne $files[$name]){throw 'SDK worker source changed during build.'}}
    foreach($name in @($program,'on12_reconstruction_worker_fixture.exe','cpu-result.private.json')){$files[$name]=(Get-FileHash -LiteralPath $name -Algorithm SHA256).Hash.ToLowerInvariant()}
    @{format='s7-on12-reconstruction-worker-build-v2';role=$Role;architecture=$architecture;cpu_only=$true;wire_bytes=@(160,168,128);build_sha256=(Get-FileHash -LiteralPath $PSCommandPath -Algorithm SHA256).Hash.ToLowerInvariant();
        resolve_build=$resolve.Substring($repository.TrimEnd('\').Length+1).Replace('\','/');resolve_manifest_sha256=$resolveHash;fsr_build=$fsr.Substring($repository.TrimEnd('\').Length+1).Replace('\','/');fsr_manifest_sha256=$fsrHash;
        dlss_build=$dlss.Substring($repository.TrimEnd('\').Length+1).Replace('\','/');dlss_manifest_sha256=$dlssHash;fg_sdk=$fg.Substring($repository.TrimEnd('\').Length+1).Replace('\','/');fg_manifest_sha256=$fgHash;files=$files} | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath 'on12-reconstruction-worker-build.json' -Encoding utf8
}finally{Pop-Location}
