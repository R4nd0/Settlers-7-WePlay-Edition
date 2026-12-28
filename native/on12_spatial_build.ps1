param([Parameter(Mandatory=$true)][string]$OutputDirectory)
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
$names=@('on12_frame_context.h','on12_frame_context.cpp','on12_spatial_pass.h','on12_spatial_pass.cpp','on12_spatial_pass.hlsl','on12_spatial_gpu.cpp','on12_spatial_hook.cpp','on12_spatial_hook.def','water_on12_identity.h','on12_output_window.h','on12_output_window.cpp','on12_output_window_fixture.cpp','on12_scene_targets.h','on12_scene_targets.cpp','on12_scene_boundary.h','on12_fog_finite.h','on12_scene_abi_fixture.cpp','on12_temporal_inputs.h','on12_temporal_inputs_fixture.cpp','on12_depth_capture.h','on12_native_scope.h','on12_native_scope_fixture.cpp','on12_native_temporal.h','on12_native_temporal.cpp','on12_scene_projection.h','on12_temporal.h','on12_temporal.cpp')
$files=@{}
# Modules and features of on12_spatial_hook.cpp (docs/ON12-HOOK-MODULES.md): every file of that name.
$names+=@(Get-ChildItem -LiteralPath $PSScriptRoot -Filter 'on12_spatial_hook_*.h' -File | Sort-Object Name | ForEach-Object Name)
$names+=@('on12_hook_feature.h','on12_hook_feature_fixture.cpp','on12_feature_hold_gpu.h','on12_hook_cost_gpu.h')
$names+='windows_system_file.h'
$names+='on12_alpha_history_policy.h'
$names+=@('on12_alpha_dependencies.h','on12_colour_motion_policy.h','on12_native_colour_packet.h','on12_pose_bindings.h')
$names+='on12_scene_extent.h'
$names+='on12_scene_capture.h'
$names+=@('on12_frame_generation_wire.h','on12_presentation_control.h','on12_worker_presentation.h','on12_own_present.h','on12_loading_control.h','on12_worker_presentation_fixture.cpp','on12_frame_pacing_policy.h','on12_remaster_relief.h','on12_frame_limiter.h','on12_frame_pacing_fixture.cpp');$names+=@('on12_reconstruction_session.h','on12_reconstruction_session.cpp','on12_reconstruction_resolve.h','on12_reconstruction_resolve.cpp','on12_reconstruction_resolve.hlsl',
    'on12_reconstruction_depth.h','on12_reconstruction_depth_pass.h','on12_reconstruction_link.h','on12_reconstruction_worker_protocol.h','on12_reconstruction_protocol.h')
$names+=@('on12_projection_binding.h','on12_projection_jitter.h','on12_projection_jitter_fixture.cpp','on12_native_temporal_gpu.cpp','on12_jitter_program.h')
$names+=@('on12_frame_temporal_gpu.h','on12_temporal_camera.h','on12_temporal_camera.cpp','on12_temporal_camera.hlsl','on12_temporal_camera_pass.h','on12_temporal_camera_pass.cpp','on12_temporal_pass.h','on12_temporal_pass.cpp','on12_temporal.hlsl','on12_temporal_graph.h','on12_temporal_graph.cpp','on12_temporal_pipeline.h','on12_temporal_pipeline.cpp')
$names+=@('on12_motion_pose.h','on12_motion_pose_fixture.cpp')
$names+=@('on12_resource_lifetime.h','on12_doodad_lifetime.h','on12_wrapper_teardown.h')
$names+=@('on12_motion_binding.h','on12_motion_binding.cpp','on12_motion_assets.h')
$names+=@('on12_native_mailbox.h','on12_native_mailbox_link.h')
$names+=@('on12_native_motion_client.h','on12_native_motion_packet.h','on12_pose_history.h')
$names+=@('on12_reactive_probe.h','on12_reactive_probe_fixture.cpp')
$names+=@('on12_reactive_sources.h')
$names+=@('on12_sun_mask_pass.h','on12_scene_light.h','on12_scene_light_fixture.cpp','on12_frame_generation_camera.h','remaster_frame_contract.h','on12_remaster_passes.h','on12_rest_hold.h','on12_rest_hold.cpp','on12_rest_hold.hlsl','on12_rest_hold_fixture.cpp','remaster_material.h','remaster_water.h','remaster_ui.h','remaster_marks.h','remaster_foliage.h','remaster_roads.h')
$names+=@('remaster_farground.h','remaster_slots.h')
$names+='remaster_fx.h'
$names+='remaster_units.h'
$names+='remaster_cloth.h'
$names+=@('remaster_shadow.h','remaster_shadow_mix.h','remaster_dissolve.h','remaster_cards.h')
$temporalSources=@('on12_temporal_camera.cpp','on12_temporal_camera_pass.cpp','on12_temporal_pass.cpp','on12_temporal_graph.cpp','on12_temporal_pipeline.cpp')
$temporalSources+='on12_motion_binding.cpp'
$temporalSources+=@('on12_reconstruction_session.cpp','on12_reconstruction_resolve.cpp','on12_rest_hold.cpp')
foreach($name in $names){Copy-Item -LiteralPath (Join-Path $PSScriptRoot $name) -Destination $output;$files[$name]=(Get-FileHash -LiteralPath (Join-Path $PSScriptRoot $name) -Algorithm SHA256).Hash.ToLowerInvariant()}
Push-Location $output
try {
    & cl.exe /nologo /std:c++17 /EHsc /MT /W4 /WX /O2 on12_reactive_probe_fixture.cpp /Fe:on12_reactive_probe_fixture.exe /link bcrypt.lib /DYNAMICBASE /NXCOMPAT /Brepro
    if($LASTEXITCODE){throw 'Reactive input probe fixture compile failed.'}
    & .\on12_reactive_probe_fixture.exe
    if($LASTEXITCODE){throw 'Reactive input probe fixture failed.'}
    & cl.exe /nologo /std:c++17 /EHsc /MT /W4 /WX /O2 on12_hook_feature_fixture.cpp /Fe:on12_hook_feature_fixture.exe /link /DYNAMICBASE /NXCOMPAT /Brepro
    if($LASTEXITCODE){throw 'Hook feature fixture compile failed.'}
    & .\on12_hook_feature_fixture.exe
    if($LASTEXITCODE){throw 'Hook feature fixture failed.'}
    & cl.exe /nologo /std:c++17 /EHsc /MT /W4 /WX /O2 on12_motion_pose_fixture.cpp /Fe:on12_motion_pose_fixture.exe /link d3dcompiler.lib /DYNAMICBASE /NXCOMPAT /Brepro
    if($LASTEXITCODE){throw 'Motion pose fixture compile failed.'}
    & .\on12_motion_pose_fixture.exe
    if($LASTEXITCODE){throw 'Motion pose fixture failed.'}
    & cl.exe /nologo /std:c++17 /EHsc /MT /W4 /WX /O2 on12_temporal.cpp on12_temporal_camera.cpp on12_projection_jitter_fixture.cpp /Fe:on12_projection_jitter_fixture.exe /link d3dcompiler.lib bcrypt.lib /DYNAMICBASE /NXCOMPAT /Brepro
    if($LASTEXITCODE){throw 'Ordered projection fixture compile failed.'}
    & .\on12_projection_jitter_fixture.exe
    if($LASTEXITCODE){throw 'Ordered projection fixture failed.'}
    & cl.exe /nologo /std:c++17 /EHsc /MT /W4 /WX /O2 /DS7_ORDERED_PROJECTION_GPU_FIXTURE on12_temporal.cpp on12_native_temporal_gpu.cpp /Fe:on12_projection_jitter_gpu.exe /link d3d12.lib d3dcompiler.lib user32.lib bcrypt.lib /DYNAMICBASE /NXCOMPAT /Brepro
    if($LASTEXITCODE){throw 'Ordered projection GPU fixture compile failed.'}
    & cl.exe /nologo /std:c++17 /EHsc /MT /W4 /WX /O2 /DS7_NATIVE_TEMPORAL_CPU_FIXTURE on12_native_temporal.cpp on12_temporal.cpp on12_native_scope_fixture.cpp /Fe:on12_native_scope_fixture.exe /link bcrypt.lib /DYNAMICBASE /NXCOMPAT /Brepro
    if($LASTEXITCODE){throw 'Native scene scope fixture compile failed.'}
    & .\on12_native_scope_fixture.exe
    if($LASTEXITCODE){throw 'Native scene scope fixture failed.'}
    $shader=[IO.File]::ReadAllText((Join-Path $output 'on12_spatial_pass.hlsl'))
    if($shader.Contains(')WEPLAY"')){throw 'Shader contains the embedding delimiter.'}
    [IO.File]::WriteAllText((Join-Path $output 'on12_spatial_shader.generated.h'),'constexpr char On12SpatialShader[]=R"WEPLAY('+$shader+')WEPLAY";')
    foreach($entry in @(@('on12_temporal.hlsl','On12TemporalShader'),@('on12_temporal_camera.hlsl','On12TemporalCameraShader'),@('on12_reconstruction_resolve.hlsl','On12ReconstructionResolveShader'),@('on12_rest_hold.hlsl','On12RestHoldShader'))){
        $shader=[IO.File]::ReadAllText((Join-Path $output $entry[0]))
        if($shader.Contains(')WEPLAY"')){throw 'Temporal shader contains the embedding delimiter.'}
        [IO.File]::AppendAllText((Join-Path $output 'on12_spatial_shader.generated.h'),"`nconstexpr char "+$entry[1]+'[]=R"WEPLAY('+$shader+')WEPLAY";')
    }
    & cl.exe /nologo /std:c++17 /EHsc /MT /W4 /WX /O2 on12_scene_abi_fixture.cpp /Fe:on12_scene_abi_fixture.exe /link /DYNAMICBASE /NXCOMPAT /Brepro
    if($LASTEXITCODE){throw 'On12 scene SDK ABI fixture compile failed.'}
    & .\on12_scene_abi_fixture.exe
    if($LASTEXITCODE){throw 'On12 scene SDK ABI fixture failed.'}
    & cl.exe /nologo /std:c++17 /EHsc /MT /W4 /WX /O2 on12_temporal_inputs_fixture.cpp /Fe:on12_temporal_inputs_fixture.exe /link /DYNAMICBASE /NXCOMPAT /Brepro
    if($LASTEXITCODE){throw 'On12 temporal input fixture compile failed.'}
    & .\on12_temporal_inputs_fixture.exe
    if($LASTEXITCODE){throw 'On12 temporal input fixture failed.'}
    & cl.exe /nologo /std:c++17 /EHsc /MT /W4 /WX /O2 on12_output_window.cpp on12_output_window_fixture.cpp /Fe:on12_output_window_fixture.exe /link user32.lib bcrypt.lib /DYNAMICBASE /NXCOMPAT /Brepro
    if($LASTEXITCODE){throw 'On12 output window fixture compile failed.'}
    & .\on12_output_window_fixture.exe
    if($LASTEXITCODE){throw 'On12 output window fixture failed.'}
    & cl.exe /nologo /std:c++17 /EHsc /MT /W4 /WX /O2 on12_worker_presentation_fixture.cpp /Fe:on12_worker_presentation_fixture.exe /link /DYNAMICBASE /NXCOMPAT /Brepro
    if($LASTEXITCODE){throw 'Worker presentation fixture compile failed.'}
    & .\on12_worker_presentation_fixture.exe
    if($LASTEXITCODE){throw 'Worker presentation fixture failed.'}
    & cl.exe /nologo /std:c++17 /EHsc /MT /W4 /WX /O2 on12_rest_hold_fixture.cpp on12_rest_hold.cpp /Fe:on12_rest_hold_fixture.exe /link d3d12.lib dxgi.lib d3dcompiler.lib /DYNAMICBASE /NXCOMPAT /Brepro
    if($LASTEXITCODE){throw 'Rest hold fixture compile failed.'}
    & .\on12_rest_hold_fixture.exe
    if($LASTEXITCODE){throw 'Rest hold fixture failed.'}
    & cl.exe /nologo /std:c++17 /EHsc /MT /W4 /WX /O2 on12_scene_light_fixture.cpp /Fe:on12_scene_light_fixture.exe /link /DYNAMICBASE /NXCOMPAT /Brepro
    if($LASTEXITCODE){throw 'Scene light fixture compile failed.'}
    & .\on12_scene_light_fixture.exe
    if($LASTEXITCODE){throw 'Scene light fixture failed.'}
    & cl.exe /nologo /std:c++17 /EHsc /MT /W4 /WX /O2 on12_frame_pacing_fixture.cpp /Fe:on12_frame_pacing_fixture.exe /link user32.lib gdi32.lib /DYNAMICBASE /NXCOMPAT /Brepro
    if($LASTEXITCODE){throw 'Frame pacing fixture compile failed.'}
    & .\on12_frame_pacing_fixture.exe
    if($LASTEXITCODE){throw 'Frame pacing fixture failed.'}
    & cl.exe /nologo /std:c++17 /EHsc /MT /W4 /WX /O2 /fp:strict /LD on12_frame_context.cpp on12_spatial_pass.cpp on12_spatial_hook.cpp on12_output_window.cpp on12_scene_targets.cpp on12_temporal.cpp @temporalSources /Fe:WePlayOn12SpatialLab.dll /link /DEF:on12_spatial_hook.def dxgi.lib d3d12.lib d3dcompiler.lib bcrypt.lib user32.lib gdi32.lib /DYNAMICBASE /NXCOMPAT /Brepro
    if($LASTEXITCODE){throw 'On12 spatial host compile failed.'}
    & cl.exe /nologo /std:c++17 /EHsc /MT /W4 /WX /O2 /fp:strict /DS7_ON12_SPATIAL_GPU_FIXTURE on12_frame_context.cpp on12_spatial_pass.cpp on12_spatial_hook.cpp on12_output_window.cpp on12_scene_targets.cpp on12_spatial_gpu.cpp on12_temporal.cpp @temporalSources /Fe:on12_spatial_gpu.exe /link dxgi.lib d3d12.lib d3dcompiler.lib user32.lib gdi32.lib bcrypt.lib /DYNAMICBASE /NXCOMPAT /Brepro
    if($LASTEXITCODE){throw 'On12 spatial GPU fixture compile failed.'}
    foreach($name in $names){if((Get-FileHash -LiteralPath (Join-Path $PSScriptRoot $name) -Algorithm SHA256).Hash.ToLowerInvariant() -ne $files[$name]){throw 'Spatial source changed during compilation.'}}
    $files['on12_spatial_gpu.exe']=(Get-FileHash -LiteralPath 'on12_spatial_gpu.exe' -Algorithm SHA256).Hash.ToLowerInvariant()
    $files['WePlayOn12SpatialLab.dll']=(Get-FileHash -LiteralPath 'WePlayOn12SpatialLab.dll' -Algorithm SHA256).Hash.ToLowerInvariant()
    $files['on12_output_window_fixture.exe']=(Get-FileHash -LiteralPath 'on12_output_window_fixture.exe' -Algorithm SHA256).Hash.ToLowerInvariant()
    $files['on12_worker_presentation_fixture.exe']=(Get-FileHash -LiteralPath 'on12_worker_presentation_fixture.exe' -Algorithm SHA256).Hash.ToLowerInvariant()
    $files['on12_scene_abi_fixture.exe']=(Get-FileHash -LiteralPath 'on12_scene_abi_fixture.exe' -Algorithm SHA256).Hash.ToLowerInvariant()
    $files['on12_temporal_inputs_fixture.exe']=(Get-FileHash -LiteralPath 'on12_temporal_inputs_fixture.exe' -Algorithm SHA256).Hash.ToLowerInvariant()
    $files['on12_native_scope_fixture.exe']=(Get-FileHash -LiteralPath 'on12_native_scope_fixture.exe' -Algorithm SHA256).Hash.ToLowerInvariant()
    foreach($name in @('on12_projection_jitter_fixture.exe','on12_projection_jitter_gpu.exe')){$files[$name]=(Get-FileHash -LiteralPath $name -Algorithm SHA256).Hash.ToLowerInvariant()}
    $files['on12_motion_pose_fixture.exe']=(Get-FileHash -LiteralPath 'on12_motion_pose_fixture.exe' -Algorithm SHA256).Hash.ToLowerInvariant()
    $files['on12_reactive_probe_fixture.exe']=(Get-FileHash -LiteralPath 'on12_reactive_probe_fixture.exe' -Algorithm SHA256).Hash.ToLowerInvariant()
    $manifest=@{format='s7-on12-spatial-build-v1';settings_bytes=16;build_sha256=(Get-FileHash -LiteralPath $PSCommandPath -Algorithm SHA256).Hash.ToLowerInvariant();files=$files}
    $manifest | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath 'on12-spatial-build.json' -Encoding utf8
    $manifest | ConvertTo-Json -Depth 4 -Compress
} finally {Pop-Location}
