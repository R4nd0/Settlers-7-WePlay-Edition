param([Parameter(Mandatory=$true)][string]$OutputDirectory,[Parameter(Mandatory=$true)][string]$ResolveBuild,[Parameter(Mandatory=$true)][string]$FsrBuild,[Parameter(Mandatory=$true)][string]$FgSdk,[string]$DlssBuild)
# Release build of the x64 FSR/frame generation worker (docs/ON12-PRODUCT-INTEGRATION.md).
# Same sources and wire protocol as on12_reconstruction_worker_build.ps1. Without
# -DlssBuild it holds no NVIDIA NGX/DLSS code (on12_dlss_unavailable.cpp) and no DLSS
# runtime; with it, the signed nvngx_dlss.dll, nvngx_dlssg.dll and their licence are added. The
# precompiled scene shaders and the signed AMD DLLs are taken from the given builds
# and checked against their manifests.
$ErrorActionPreference='Stop'
$repository=[IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'));$output=[IO.Path]::GetFullPath($OutputDirectory)
$resolve=[IO.Path]::GetFullPath($ResolveBuild);$fsr=[IO.Path]::GetFullPath($FsrBuild);$fg=[IO.Path]::GetFullPath($FgSdk)
if(!$output.StartsWith((Join-Path $repository 'work')+[IO.Path]::DirectorySeparatorChar,[StringComparison]::OrdinalIgnoreCase) -or (Test-Path -LiteralPath $output)){throw 'Use a fresh build directory below work/.'}
function Pin($path){(Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash.ToLowerInvariant()}
$resolveManifest=Get-Content -LiteralPath (Join-Path $resolve 'on12-reconstruction-resolve-build.json') -Raw | ConvertFrom-Json
$fsrManifest=Get-Content -LiteralPath (Join-Path $fsr 'on12-fsr-build.json') -Raw | ConvertFrom-Json
$fgManifest=Get-Content -LiteralPath (Join-Path $fg 'reconstruction-amd-fg-sdk.private.json') -Raw | ConvertFrom-Json
$finder=Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio/Installer/vswhere.exe';$installation=& $finder -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if(!$installation){throw 'Visual Studio C++ Build Tools are required.'}
$lines=& $env:ComSpec /d /c "call `"$(Join-Path $installation 'VC/Auxiliary/Build/vcvarsall.bat')`" amd64 >nul && set"
if($LASTEXITCODE){throw 'Cannot initialize the compiler.'}
foreach($line in $lines){$at=$line.IndexOf('=');if($at -gt 0){[Environment]::SetEnvironmentVariable($line.Substring(0,$at),$line.Substring($at+1),'Process')}}
$names=@('on12_reconstruction_protocol.h','on12_reconstruction_worker_protocol.h','on12_reconstruction_link.h','on12_reconstruction_worker_fixture.cpp',
    'on12_reconstruction_depth.h','on12_reconstruction_depth_pass.h','on12_reconstruction_depth_cases.h','on12_reconstruction_transport_gpu.h',
    'on12_reconstruction_resolve.h','on12_reconstruction_resolve.cpp','on12_spatial_pass.h','on12_spatial_pass.cpp',
    'on12_reconstruction_backend.h','on12_fsr_parameters.h','on12_fsr_selection.h','on12_fsr_rest.h','on12_fsr_rest.hlsl','on12_fsr_still.h','on12_fsr_still.hlsl','on12_fsr_still_fixture.cpp','on12_fsr_device.h','on12_fsr_backend.h','on12_fsr_backend.cpp','on12_reconstruction_worker.cpp','on12_temporal.h','on12_temporal.cpp','on12_temporal_camera.h','on12_temporal_camera.cpp',
    'on12_dlss_backend.h','on12_dlss_generation.h','on12_dlss_unavailable.cpp','on12_reconstruction_provider.h','on12_reconstruction_provider.cpp',
    'on12_frame_generation.h','on12_frame_generation.cpp','on12_frame_generation_movers.h','on12_frame_generation_movers.hlsl','on12_frame_generation_movers_fixture.cpp','on12_frame_generation_wire.h','on12_frame_pacing_policy.h','on12_frame_generation_camera.h','on12_frame_generation_camera_fixture.cpp','remaster_frame_contract.h',
    'on12_remaster_passes.h','on12_remaster_worker.h','remaster_graph.h','remaster_graph.cpp','remaster_effects.h','remaster_effects.cpp','remaster_common.hlsli','remaster_ao.hlsl','remaster_look.hlsl')
$dlss=$null;$dlssSource='on12_dlss_unavailable.cpp';$dlssOptions=@();$dlssLibrary=@()
if($DlssBuild){
    $dlss=[IO.Path]::GetFullPath($DlssBuild);& python -m tools.graphics_lab.on12_dlss --build $dlss | Out-Null
    if($LASTEXITCODE){throw 'The official DLSS dependency is not verified.'}
    $dlssSource=@('on12_dlss_backend.cpp','on12_dlss_generation.cpp');$dlssOptions=@('/I'+(Join-Path $dlss 'sdk/include'));$dlssLibrary=@((Join-Path $dlss 'sdk/lib/Windows_x86_64/x64/nvsdk_ngx_s.lib'),'shlwapi.lib','version.lib')
    $names=@($names | Where-Object {$_ -ne 'on12_dlss_unavailable.cpp'})+@('on12_dlss_backend.cpp','on12_dlss_generation.cpp','on12_dlss_parameters.h')}
New-Item -ItemType Directory -Path $output | Out-Null;$files=@{}
foreach($name in $names){Copy-Item -LiteralPath (Join-Path $PSScriptRoot $name) -Destination $output;$files[$name]=Pin (Join-Path $PSScriptRoot $name)}
foreach($name in @('resolve-vs.bin','prepare-ps.bin','compose-ps.bin','spatial-vs.bin','spatial-ps.bin')){
    $source=Join-Path $resolve $name;if((Pin $source) -ne $resolveManifest.files.$name){throw "Scene shader $name differs from its build manifest."}
    Copy-Item -LiteralPath $source -Destination $output;$files[$name]=Pin $source}
foreach($pair in @(@($fsr,'sdk/Kits/FidelityFX/signedbin/amd_fidelityfx_loader_dx12.dll'),@($fsr,'sdk/Kits/FidelityFX/signedbin/amd_fidelityfx_upscaler_dx12.dll'),@($fg,'Kits/FidelityFX/signedbin/amd_fidelityfx_framegeneration_dx12.dll'))){
    $source=Join-Path $pair[0] $pair[1];$name=Split-Path -Leaf $source
    # AMD signs these DLLs; keep them byte-identical to the SDK release.
    $signature=Get-AuthenticodeSignature -LiteralPath $source
    if($signature.Status -ne 'Valid' -or $signature.SignerCertificate.Subject -notmatch 'Advanced Micro Devices'){throw "$name is not validly signed by AMD."}
    Copy-Item -LiteralPath $source -Destination $output;$files[$name]=Pin $source}
Copy-Item -LiteralPath (Join-Path $fsr 'sdk/Kits/FidelityFX/docs/license.md') -Destination (Join-Path $output 'AMD-FSR-LICENSE.txt');$files['AMD-FSR-LICENSE.txt']=Pin (Join-Path $output 'AMD-FSR-LICENSE.txt')
if($dlss){
    foreach($name in @('nvngx_dlss.dll','nvngx_dlssg.dll')){$source=Join-Path $dlss ('sdk/lib/Windows_x86_64/rel/'+$name);$signature=Get-AuthenticodeSignature -LiteralPath $source
        if($signature.Status -ne 'Valid' -or $signature.SignerCertificate.Subject -notmatch 'NVIDIA'){throw "$name is not validly signed by NVIDIA."}
        Copy-Item -LiteralPath $source -Destination $output;$files[$name]=Pin $source}
    Copy-Item -LiteralPath (Join-Path $dlss 'sdk/LICENSE.txt') -Destination (Join-Path $output 'NVIDIA-DLSS-LICENSE.txt');$files['NVIDIA-DLSS-LICENSE.txt']=Pin (Join-Path $output 'NVIDIA-DLSS-LICENSE.txt')}
$include='/I'+(Join-Path $fsr 'sdk/Kits/FidelityFX');$fgInclude=Join-Path $output 'fg-include/Kits/FidelityFX'
Push-Location $output
try {
    & cl.exe /nologo /std:c++17 /EHsc /MT /W4 /WX /O2 on12_reconstruction_worker_fixture.cpp /Fe:on12_reconstruction_worker_fixture.exe /link /DYNAMICBASE /NXCOMPAT /Brepro
    if($LASTEXITCODE){throw 'Worker ABI fixture compilation failed.'}
    & .\on12_reconstruction_worker_fixture.exe | Out-Null
    if($LASTEXITCODE){throw 'Worker ABI/timeline validation failed.'}
    & cl.exe /nologo /std:c++17 /EHsc /MT /W4 /WX /O2 on12_frame_generation_camera_fixture.cpp /Fe:on12_frame_generation_camera_fixture.exe /link /DYNAMICBASE /NXCOMPAT /Brepro
    if($LASTEXITCODE){throw 'Frame generation camera fixture compilation failed.'}
    & .\on12_frame_generation_camera_fixture.exe | Out-Null
    if($LASTEXITCODE){throw 'Frame generation camera basis validation failed.'}
    & (Join-Path $PSScriptRoot 'on12_remaster_shaders.ps1') -Directory $output;$files['remaster_shaders.h']=Pin 'remaster_shaders.h'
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
    & cl.exe /nologo /std:c++17 /EHsc /MT /W4 /WX /O2 on12_fsr_still_fixture.cpp /Fe:on12_fsr_still_fixture.exe /link /DYNAMICBASE /NXCOMPAT /Brepro
    if($LASTEXITCODE){throw 'Still view fixture compilation failed.'}
    & .\on12_fsr_still_fixture.exe | Out-Host
    if($LASTEXITCODE){throw 'Still view fixture failed.'}
    $files['on12_fsr_rest.shader.h']=Pin 'on12_fsr_rest.shader.h'
    New-Item -ItemType Directory -Path $fgInclude | Out-Null;Copy-Item -Recurse -LiteralPath (Join-Path $fsr 'sdk/Kits/FidelityFX/api') -Destination $fgInclude;Copy-Item -Recurse -LiteralPath (Join-Path $fsr 'sdk/Kits/FidelityFX/upscalers') -Destination $fgInclude;Copy-Item -Recurse -LiteralPath (Join-Path $fg 'Kits/FidelityFX/framegeneration') -Destination $fgInclude
    & cl.exe /nologo /std:c++17 /EHsc /MT /W4 /WX /O2 /fp:strict ('/I'+$fgInclude) $include $dlssOptions on12_fsr_backend.cpp $dlssSource on12_reconstruction_provider.cpp on12_frame_generation.cpp remaster_graph.cpp remaster_effects.cpp on12_temporal.cpp on12_temporal_camera.cpp on12_reconstruction_worker.cpp /Fe:on12_reconstruction_worker.exe /link $dlssLibrary d3d12.lib dxgi.lib user32.lib advapi32.lib shell32.lib shlwapi.lib version.lib /DYNAMICBASE /NXCOMPAT /Brepro
    if($LASTEXITCODE){throw 'Worker compilation failed.'}
    foreach($name in $names){if((Pin (Join-Path $PSScriptRoot $name)) -ne $files[$name]){throw 'Worker source changed during build.'}}
    $files['on12_reconstruction_worker.exe']=Pin 'on12_reconstruction_worker.exe'
    $manifest=@{format='s7-on12-product-worker-build-v1';build_sha256=(Pin $PSCommandPath);dlss=[bool]$dlss;resolve_manifest_sha256=(Pin (Join-Path $resolve 'on12-reconstruction-resolve-build.json'));fsr_sdk_commit=$fsrManifest.sdk_commit;fg_sdk=$fgManifest.sdk;files=$files}
    $manifest | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath 'on12-product-worker-build.json' -Encoding utf8
    $manifest | ConvertTo-Json -Depth 4 -Compress
}finally{Pop-Location}
