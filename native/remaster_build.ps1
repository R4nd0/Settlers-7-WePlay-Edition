# Builds the remaster pass graph with its fixtures (x64) and the frame contract
# fixture (x86 and x64) and runs the checks that need no recorded frame.
# -Quick, while tuning: only the GPU fixture, checked on the graphics card.
param([Parameter(Mandatory=$true)][string]$OutputDirectory,[switch]$SkipGpu,[switch]$Quick)
$ErrorActionPreference='Stop'
$repository=[IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'));$output=[IO.Path]::GetFullPath($OutputDirectory)
if(!$output.StartsWith((Join-Path $repository 'work')+[IO.Path]::DirectorySeparatorChar,[StringComparison]::OrdinalIgnoreCase) -or (Test-Path -LiteralPath $output)){throw 'Use a fresh remaster build below work/.'}
$finder=Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio/Installer/vswhere.exe'
$installation=& $finder -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if(!$installation){throw 'Visual Studio C++ Build Tools are required.'}
$setup=Join-Path $installation 'VC/Auxiliary/Build/vcvarsall.bat';$original=@{};Get-ChildItem Env: | ForEach-Object{$original[$_.Name]=$_.Value}
function Use-Compiler([string]$Target){
    foreach($entry in $original.GetEnumerator()){[Environment]::SetEnvironmentVariable($entry.Key,$entry.Value,'Process')}
    $env:Path="$env:SystemRoot\System32;$env:SystemRoot;$env:SystemRoot\System32\Wbem;$(Split-Path $finder)"  # a long user path breaks vcvarsall
    $lines=& $env:ComSpec /d /c "call `"$setup`" $Target >nul && set";if($LASTEXITCODE){throw "Cannot initialize the $Target compiler."}
    foreach($line in $lines){$at=$line.IndexOf('=');if($at -gt 0){[Environment]::SetEnvironmentVariable($line.Substring(0,$at),$line.Substring($at+1),'Process')}}
}
$names=@('remaster_common.hlsli','remaster_ao.hlsl','remaster_look.hlsl','remaster_test.hlsl','remaster_graph.h','remaster_graph.cpp','remaster_effects.h','remaster_effects.cpp','remaster_gpu.cpp','on12_remaster_passes.h','on12_remaster_relief.h',
    'remaster_frame_contract.h','remaster_frame_contract_fixture.cpp','on12_reconstruction_protocol.h','on12_reconstruction_worker_protocol.h','on12_reconstruction_depth.h',
    'on12_reconstruction_depth_pass.h','on12_reconstruction_depth_cases.h','on12_reconstruction_transport_gpu.h','on12_frame_generation_camera.h')
New-Item -ItemType Directory -Path $output | Out-Null;$files=[ordered]@{}
foreach($name in $names){Copy-Item -LiteralPath (Join-Path $PSScriptRoot $name) -Destination $output;$files[$name]=(Get-FileHash -LiteralPath (Join-Path $output $name) -Algorithm SHA256).Hash.ToLowerInvariant()}
$flags=@('/nologo','/std:c++17','/EHsc','/MT','/W4','/WX','/O2','/fp:strict');$link=@('/link','/DYNAMICBASE','/NXCOMPAT','/Brepro')
Push-Location $output
try{
    Use-Compiler 'amd64'
    foreach($set in @(@('remaster_ao.hlsl','remaster_shaders.h',@('Linearize','Halve','Normals','Jumps','Broken','Crowns','Occlusion','Contact','DenoiseNear','DenoiseFar','Apply','FormStart','FormA','FormB','FormC','FormD','Wide','Form','FormSmooth','FormKeep','Relight','Emit','EmitHalf','Trace','Untile','SpreadA','SpreadB','Indirect','SunRay','FarRay','FootRay','GroundSoft','GroundShade','CloudMap','CloudShadow')),
        @('remaster_look.hlsl','remaster_shaders.h',@('Light','Shrink','Bounce','SmoothA','SmoothB','SmoothC','Aerial','Open','ShaftNear','ShaftFar','Shafts','Land','ClearMarks','MarkLand','KeepLand','WetLand','Mist','SoftMist','ValleyFog','Highlights','BloomDown','BloomUp','ToneMap','BaseA','BaseB','BaseC','Finish')),@('remaster_test.hlsl','remaster_test_shaders.h',@('Accumulate','Show','Invert')))){
        # Windows headers must precede the BYTE arrays; every user includes d3d12.h first.
        if(!(Test-Path -LiteralPath $set[1])){Set-Content -LiteralPath $set[1] -Value '#pragma once' -Encoding ascii}
        foreach($entry in $set[2]){
            & fxc.exe /nologo /T cs_5_0 /O3 /WX /E $entry /Vn "g_$entry" /Fh "$entry.shader.h" $set[0] | Out-Null;if($LASTEXITCODE){throw "Shader $entry failed."}
            Get-Content -LiteralPath "$entry.shader.h" | Where-Object{$_ -notmatch '^\s*//'} | Add-Content -LiteralPath $set[1] -Encoding ascii}
    }
    & cl.exe @flags remaster_graph.cpp remaster_effects.cpp remaster_gpu.cpp /Fe:remaster_gpu.exe @link d3d12.lib dxgi.lib;if($LASTEXITCODE){throw 'GPU fixture failed to compile.'}
    if($Quick){.\remaster_gpu.exe check;if($LASTEXITCODE){throw 'GPU fixture failed (gpu).'};return}
    & cl.exe @flags remaster_frame_contract_fixture.cpp /Fe:remaster_frame_contract_fixture-x64.exe @link;if($LASTEXITCODE){throw 'Contract fixture x64 failed to compile.'}
    Use-Compiler 'amd64_x86'
    & cl.exe @flags remaster_frame_contract_fixture.cpp /Fe:remaster_frame_contract_fixture-x86.exe @link;if($LASTEXITCODE){throw 'Contract fixture x86 failed to compile.'}
    $results=[ordered]@{}
    foreach($architecture in 'x86','x64'){$result=& ".\remaster_frame_contract_fixture-$architecture.exe";if($LASTEXITCODE){throw "Contract fixture $architecture failed."};$result;$results["contract_$architecture"]=$result | ConvertFrom-Json}
    # The software adapter is always checked; -SkipGpu leaves out the graphics card.
    foreach($case in $(if($SkipGpu){,'warp'}else{'warp','gpu'})){$arguments=@('check');if($case -eq 'warp'){$arguments+='warp'}
        $result=& .\remaster_gpu.exe @arguments;if($LASTEXITCODE){throw "GPU fixture failed ($case)."};$result;$results[$case]=$result | Select-Object -Last 1 | ConvertFrom-Json}  # the fixture may say more before its result
    if(!$results.warp.debug_layer){Write-Warning 'No D3D12 debug layer on this PC (Windows feature Graphics Tools): API misuse was not checked.'}
    foreach($name in 'remaster_shaders.h','remaster_gpu.exe','remaster_frame_contract_fixture-x86.exe','remaster_frame_contract_fixture-x64.exe'){$files[$name]=(Get-FileHash -LiteralPath $name -Algorithm SHA256).Hash.ToLowerInvariant()}
    [ordered]@{format='s7-remaster-build-v1';results=$results;files=$files} | ConvertTo-Json -Depth 5 | Set-Content -LiteralPath 'remaster-build.json' -Encoding utf8
}finally{Pop-Location;foreach($entry in $original.GetEnumerator()){[Environment]::SetEnvironmentVariable($entry.Key,$entry.Value,'Process')}}
