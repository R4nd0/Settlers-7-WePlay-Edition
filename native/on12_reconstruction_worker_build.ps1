param([Parameter(Mandatory=$true)][string]$OutputDirectory,[Parameter(Mandatory=$true)][string]$ResolveBuild,[Parameter(Mandatory=$true)][string]$FsrBuild,[ValidateSet('producer','worker')][string]$Role='worker')
$ErrorActionPreference='Stop';$repository=[IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'));$output=[IO.Path]::GetFullPath($OutputDirectory);$resolve=[IO.Path]::GetFullPath($ResolveBuild);$fsr=[IO.Path]::GetFullPath($FsrBuild)
if(!$output.StartsWith((Join-Path $repository 'work')+[IO.Path]::DirectorySeparatorChar,[StringComparison]::OrdinalIgnoreCase) -or (Test-Path -LiteralPath $output)){throw 'Use a fresh SDK worker build below work/.'}
& python -m tools.graphics_lab.on12_reconstruction_resolve --build $resolve
if($LASTEXITCODE){throw 'The scene preparation/composition dependency is not verified.'}
& python -m tools.graphics_lab.on12_fsr --build $fsr
if($LASTEXITCODE){throw 'The official FSR dependency is not verified.'}
$finder=Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio/Installer/vswhere.exe';$installation=& $finder -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if(!$installation){throw 'Visual Studio C++ Build Tools are required.'}
$setup=Join-Path $installation 'VC/Auxiliary/Build/vcvarsall.bat';$target=if($Role -eq 'worker'){'amd64'}else{'x64_x86'};$architecture=if($Role -eq 'worker'){'x64'}else{'x86'}
$lines=& $env:ComSpec /d /c "call `"$setup`" $target >nul && set"
if($LASTEXITCODE){throw 'Cannot initialize the compiler.'}
foreach($line in $lines){$at=$line.IndexOf('=');if($at -gt 0){[Environment]::SetEnvironmentVariable($line.Substring(0,$at),$line.Substring($at+1),'Process')}}
$names=@('on12_reconstruction_protocol.h','on12_reconstruction_worker_protocol.h','on12_reconstruction_link.h','on12_reconstruction_worker_fixture.cpp',
    'on12_reconstruction_depth.h','on12_reconstruction_depth_pass.h','on12_reconstruction_depth_cases.h','on12_reconstruction_transport_gpu.h',
    'on12_reconstruction_resolve.h','on12_reconstruction_resolve.cpp','on12_spatial_pass.h','on12_spatial_pass.cpp',
    'on12_reconstruction_backend.h','on12_fsr_backend.h','on12_fsr_backend.cpp','on12_reconstruction_worker.cpp','on12_reconstruction_client_gpu.cpp')
New-Item -ItemType Directory -Path $output | Out-Null;$files=@{}
foreach($name in $names){Copy-Item -LiteralPath (Join-Path $PSScriptRoot $name) -Destination $output;$files[$name]=(Get-FileHash -LiteralPath (Join-Path $PSScriptRoot $name) -Algorithm SHA256).Hash.ToLowerInvariant()}
foreach($name in @('resolve-vs.bin','prepare-ps.bin','compose-ps.bin','spatial-vs.bin','spatial-ps.bin')){Copy-Item -LiteralPath (Join-Path $resolve $name) -Destination $output;$files[$name]=(Get-FileHash -LiteralPath (Join-Path $resolve $name) -Algorithm SHA256).Hash.ToLowerInvariant()}
$resolveHash=(Get-FileHash -LiteralPath (Join-Path $resolve 'on12-reconstruction-resolve-build.json') -Algorithm SHA256).Hash.ToLowerInvariant();$fsrHash=(Get-FileHash -LiteralPath (Join-Path $fsr 'on12-fsr-build.json') -Algorithm SHA256).Hash.ToLowerInvariant()
$fsrManifest=Get-Content -LiteralPath (Join-Path $fsr 'on12-fsr-build.json') -Raw | ConvertFrom-Json
if($Role -eq 'worker'){foreach($name in @('amd_fidelityfx_loader_dx12.dll','amd_fidelityfx_upscaler_dx12.dll')){Copy-Item -LiteralPath (Join-Path $fsr ('sdk/Kits/FidelityFX/signedbin/'+$name)) -Destination $output;$files[$name]=(Get-FileHash -LiteralPath (Join-Path $output $name) -Algorithm SHA256).Hash.ToLowerInvariant()}
    Copy-Item -LiteralPath (Join-Path $fsr 'sdk/Kits/FidelityFX/docs/license.md') -Destination (Join-Path $output 'AMD-FSR-LICENSE.txt');$files['AMD-FSR-LICENSE.txt']=(Get-FileHash -LiteralPath (Join-Path $output 'AMD-FSR-LICENSE.txt') -Algorithm SHA256).Hash.ToLowerInvariant()}
$include='/I'+(Join-Path $fsr 'sdk/Kits/FidelityFX');$program=if($Role -eq 'worker'){'on12_reconstruction_worker.exe'}else{'on12_reconstruction_client_gpu.exe'}
Push-Location $output
try {
    & cl.exe /nologo /std:c++17 /EHsc /MT /W4 /WX /O2 on12_reconstruction_worker_fixture.cpp /Fe:on12_reconstruction_worker_fixture.exe /link /DYNAMICBASE /NXCOMPAT /Brepro
    if($LASTEXITCODE){throw 'SDK worker ABI fixture compilation failed.'}
    $result=& .\on12_reconstruction_worker_fixture.exe
    if($LASTEXITCODE){throw 'SDK worker ABI/timeline validation failed.'}
    $result | Set-Content -LiteralPath 'cpu-result.private.json' -Encoding utf8;$result
    if($Role -eq 'worker'){
        & cl.exe /nologo /std:c++17 /EHsc /MT /W4 /WX /O2 /fp:strict $include on12_fsr_backend.cpp on12_reconstruction_worker.cpp /Fe:on12_reconstruction_worker.exe /link d3d12.lib dxgi.lib /DYNAMICBASE /NXCOMPAT /Brepro
    }else{
        & cl.exe /nologo /std:c++17 /EHsc /MT /W4 /WX /O2 /fp:strict on12_reconstruction_resolve.cpp on12_spatial_pass.cpp on12_reconstruction_client_gpu.cpp /Fe:on12_reconstruction_client_gpu.exe /link d3d12.lib dxgi.lib /DYNAMICBASE /NXCOMPAT /Brepro
    }
    if($LASTEXITCODE){throw 'SDK worker/client compilation failed.'}
    foreach($name in $names){if((Get-FileHash -LiteralPath (Join-Path $PSScriptRoot $name) -Algorithm SHA256).Hash.ToLowerInvariant() -ne $files[$name]){throw 'SDK worker source changed during build.'}}
    foreach($name in @($program,'on12_reconstruction_worker_fixture.exe','cpu-result.private.json')){$files[$name]=(Get-FileHash -LiteralPath $name -Algorithm SHA256).Hash.ToLowerInvariant()}
    @{format='s7-on12-reconstruction-worker-build-v1';role=$Role;architecture=$architecture;cpu_only=$true;wire_bytes=@(160,168,128);build_sha256=(Get-FileHash -LiteralPath $PSCommandPath -Algorithm SHA256).Hash.ToLowerInvariant();
        resolve_build=[IO.Path]::GetRelativePath($repository,$resolve).Replace('\','/');resolve_manifest_sha256=$resolveHash;fsr_build=[IO.Path]::GetRelativePath($repository,$fsr).Replace('\','/');fsr_manifest_sha256=$fsrHash;files=$files} | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath 'on12-reconstruction-worker-build.json' -Encoding utf8
}finally{Pop-Location}
