param([Parameter(Mandatory=$true)][string]$OutputDirectory, [switch]$LocalPairLab, [switch]$LocalThreeLab, [switch]$LocalNetworkPump, [switch]$CastlePrototype, [switch]$CastleWirePrototype=$true,
      [ValidateSet(2,4)][int]$MaximumPhysicalCores=4, [switch]$GameDirectory, [switch]$ResumeCatchup, [switch]$NeoFifoLab, [switch]$NeoLogistics, [switch]$PlatformIndependent,
      [switch]$CrossplayRoomLobbyLab, [switch]$CrossplayRoomWorldLab, [switch]$CrossplayRoom)
$ErrorActionPreference = 'Stop'
$nativeSource = $PSScriptRoot
$nativeOutput = [System.IO.Path]::GetFullPath($OutputDirectory)
New-Item -ItemType Directory -Force -Path $nativeOutput | Out-Null
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
if (!(Test-Path -LiteralPath $vswhere)) { throw 'Visual Studio C++ Build Tools are required.' }
$installation = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (!$installation) { throw 'The x86/x64 C++ toolchain was not found.' }
$vcvars = Join-Path $installation 'VC\Auxiliary\Build\vcvarsall.bat'
$compilerEnvironment = & $env:ComSpec /d /c "call `"$vcvars`" x64_x86 >nul && set"
if ($LASTEXITCODE -ne 0) { throw 'Cannot initialize the x86 toolchain.' }
foreach ($line in $compilerEnvironment) {
    $position = $line.IndexOf('=')
    if ($position -gt 0) { [Environment]::SetEnvironmentVariable($line.Substring(0,$position), $line.Substring($position+1), 'Process') }
}
$common = @('/nologo','/std:c++17','/EHsc','/MT','/W4','/WX','/D_CRT_SECURE_NO_WARNINGS','/D_WINSOCK_DEPRECATED_NO_WARNINGS')
$common += "/DS7_MAX_PHYSICAL_CORES=$MaximumPhysicalCores"
if (($CrossplayRoom -or $CrossplayRoomLobbyLab) -and !$PlatformIndependent) {
    throw 'Crossplay rooms require the original standalone executable guard.'
}
if ($CrossplayRoomWorldLab -and !$CrossplayRoomLobbyLab) {
    throw 'CrossplayRoomWorldLab requires CrossplayRoomLobbyLab.'
}
if ($CrossplayRoom -or $CrossplayRoomLobbyLab) { $common += '/DS7_CROSSPLAY_ROOM_LOBBY' }
if ($CrossplayRoom -or $CrossplayRoomWorldLab) { $common += '/DS7_CROSSPLAY_ROOM_WORLD' }
$standaloneSources = @()
if ($PlatformIndependent) {
    if ($LocalPairLab -or $NeoFifoLab) { throw 'Standalone release builds accept original executable fingerprints only.' }
    $common += @('/DS7_PLATFORM_INDEPENDENT','/O2','/Oy-')
    foreach ($name in @('standalone_entry.cpp','standalone_image.cpp','standalone_profile.cpp','standalone_network_fixture.cpp','crossplay_production_launch.cpp','crossplay_production_context.cpp','crossplay_production_runtime.cpp','crossplay_channel.cpp','crossplay_participant.cpp','crossplay_admission.cpp')) {
        $standaloneSources += (Join-Path $nativeSource $name)
    }
    $standaloneSources += '/DS7_KERNEL_PROBE_LIBRARY'
}
if ($LocalPairLab) { $common += '/DS7_LOCAL_PAIR_LAB' }
if ($LocalThreeLab) {
    if (!$LocalPairLab -or $PlatformIndependent) { throw 'LocalThreeLab requires the separate LocalPairLab build.' }
    $common += '/DS7_LOCAL_THREE_LAB'
}
if ($NeoFifoLab) {
    if ($NeoLogistics) { throw 'NeoFifoLab and NeoLogistics are different candidates; select one.' }
    if (!$LocalPairLab -or $GameDirectory) { throw 'NeoFifoLab requires an isolated LocalPairLab build without GameDirectory.' }
    $common += '/DS7_NEO_FIFO_LAB'
} elseif ($NeoLogistics) {
    $common += '/DS7_NEO_LOGISTICS'
}
if ($LocalNetworkPump -or $GameDirectory -or $NeoLogistics) { $common += '/DS7_LOCAL_NETWORK_PUMP' }
if ($GameDirectory) { $common += '/DS7_GAME_DIRECTORY' }
if ($ResumeCatchup) {
    if (!$LocalNetworkPump -and !$LocalPairLab -and !$GameDirectory) { throw 'ResumeCatchup requires the native network pump.' }
    $common += '/DS7_RESUME_CATCHUP'
}
if ($CastlePrototype -or $CastleWirePrototype) { $common += '/DS7_CASTLE_PROTOTYPE' }
if ($CastleWirePrototype) { $common += '/DS7_CASTLE_WIRE_PROTOTYPE' }
function Compile-Native([string[]]$Arguments) {
    if ($NeoLogistics) { $Arguments += (Join-Path $nativeOutput 'neo_puff.obj') }
    if ($Arguments -notcontains '/link') { $Arguments += '/link' }
    # Avoid Windows' filename-based installer detection for test executables.
    $Arguments += @('/MANIFEST:EMBED', "/MANIFESTUAC:level='asInvoker' uiAccess='false'")
    if ($PlatformIndependent) { $Arguments += '/Brepro' }
    & cl.exe @common @Arguments
    if ($LASTEXITCODE -ne 0) { throw 'Native build failed.' }
}
Push-Location $nativeOutput
try {
    if ($PlatformIndependent -and !$NeoLogistics) {
        & cl.exe /nologo /c /TC /O2 /MT /W3 (Join-Path $nativeSource 'third_party/puff/puff.c') /Fo:crossplay_resume_puff.obj
        if ($LASTEXITCODE) { throw 'Crossplay saved archive inflater build failed.' }
        $standaloneSources += (Join-Path $nativeOutput 'crossplay_resume_puff.obj')
    }
    if ($NeoLogistics) {
        & cl.exe /nologo /c /TC /O2 /MT /W3 (Join-Path $nativeSource 'third_party/puff/puff.c') /Fo:neo_puff.obj
        if ($LASTEXITCODE -ne 0) { throw 'NEO saved-cache inflater build failed.' }
        Compile-Native @((Join-Path $nativeSource 'neo_save_archive_tests.cpp'), '/Fe:neo_save_archive_tests.exe')
    }
    Compile-Native @((Join-Path $nativeSource 'neo_fifo_policy_tests.cpp'), '/Fe:neo_fifo_policy_tests.exe')
    Compile-Native @((Join-Path $nativeSource 'neo_logistics_state_tests.cpp'), '/Fe:neo_logistics_state_tests.exe')
    Compile-Native @((Join-Path $nativeSource 'street_search_cull_tests.cpp'), '/Fe:street_search_cull_tests.exe')
    Compile-Native @((Join-Path $nativeSource 'turn_cost_tests.cpp'), '/Fe:turn_cost_tests.exe')
    if ($NeoLogistics) {
        Compile-Native @((Join-Path $nativeSource 'neo_logistics_tests.cpp'), (Join-Path $nativeSource 'cpu_affinity.cpp'), '/Fe:neo_logistics_tests.exe')
        Compile-Native @((Join-Path $nativeSource 'neo_distance_policy_tests.cpp'), '/Fe:neo_distance_policy_tests.exe')
        Compile-Native @((Join-Path $nativeSource 'neo_distance_tests.cpp'), (Join-Path $nativeSource 'cpu_affinity.cpp'), '/Fe:neo_distance_tests.exe')
        Compile-Native @((Join-Path $nativeSource 'neo_workshop_tests.cpp'), (Join-Path $nativeSource 'cpu_affinity.cpp'), '/Fe:neo_workshop_tests.exe')
        Compile-Native @((Join-Path $nativeSource 'neo_scarce_goods_tests.cpp'), (Join-Path $nativeSource 'cpu_affinity.cpp'), '/Fe:neo_scarce_goods_tests.exe')
    }
    if ($NeoFifoLab) {
        Compile-Native @((Join-Path $nativeSource 'neo_fifo_integration_tests.cpp'), (Join-Path $nativeSource 'cpu_affinity.cpp'), '/Fe:neo_fifo_integration_tests.exe')
        Compile-Native @((Join-Path $nativeSource 'neo_fifo_bridge_tests.cpp'), '/Fe:neo_fifo_bridge_tests.exe')
        Compile-Native @((Join-Path $nativeSource 'lab_priority_capture_tests.cpp'), (Join-Path $nativeSource 'cpu_affinity.cpp'), '/Fe:lab_priority_capture_tests.exe')
        Compile-Native @((Join-Path $nativeSource 'lab_priority_audit_tests.cpp'), '/Fe:lab_priority_audit_tests.exe')
    }
    Compile-Native @((Join-Path $nativeSource 'castle_profile_tests.cpp'), '/Fe:castle_profile_tests.exe')
    Compile-Native @((Join-Path $nativeSource 'request_task_guard_tests.cpp'), '/Fe:request_task_guard_tests.exe')
    Compile-Native @((Join-Path $nativeSource 'session_end_guard_tests.cpp'), '/Fe:session_end_guard_tests.exe')
    Compile-Native @((Join-Path $nativeSource 'castle_wire_tests.cpp'), '/Fe:castle_wire_tests.exe')
    Compile-Native @((Join-Path $nativeSource 'local_platform.cpp'), (Join-Path $nativeSource 'local_platform_tests.cpp'), '/Fe:local_platform_tests.exe')
    Compile-Native @('/LD', '/DS7_GUARD_TESTING', (Join-Path $nativeSource 'network_guard.cpp'), (Join-Path $nativeSource 'network_guard_test_exports.cpp'), '/Fe:network_guard_test.dll', '/link','ws2_32.lib','winhttp.lib','shell32.lib')
    Compile-Native @((Join-Path $nativeSource 'network_guard_tests.cpp'), '/Fe:network_guard_tests.exe', '/link','network_guard_test.lib','ws2_32.lib','winhttp.lib','shell32.lib')
    Compile-Native @((Join-Path $nativeSource 'lan_membership_tests.cpp'), '/Fe:lan_membership_tests.exe', '/link','network_guard_test.lib','ws2_32.lib')
    Compile-Native @((Join-Path $nativeSource 'adapter_rejection_test.cpp'), '/Fe:adapter_rejection_test.exe', '/link','ws2_32.lib')
    Compile-Native @((Join-Path $nativeSource 'local_connect_tests.cpp'), '/Fe:local_connect_tests.exe')
    Compile-Native @((Join-Path $nativeSource 'resume_pacing_tests.cpp'), '/Fe:resume_pacing_tests.exe')
    Compile-Native @((Join-Path $nativeSource 'terrain_angle_tests.cpp'), (Join-Path $nativeSource 'cpu_affinity.cpp'), '/Fe:terrain_angle_tests.exe')
    Compile-Native @((Join-Path $nativeSource 'workshop_angles_tests.cpp'), (Join-Path $nativeSource 'cpu_affinity.cpp'), '/Fe:workshop_angles_tests.exe')
    Compile-Native @((Join-Path $nativeSource 'map_template_tests.cpp'), (Join-Path $nativeSource 'cpu_affinity.cpp'), '/Fe:map_template_tests.exe')
    Compile-Native @((Join-Path $nativeSource 'public_key_tests.cpp'), (Join-Path $nativeSource 'cpu_affinity.cpp'), '/Fe:public_key_tests.exe')
    Compile-Native @((Join-Path $nativeSource 'cpu_affinity.cpp'), (Join-Path $nativeSource 'cpu_affinity_tests.cpp'), '/Fe:cpu_affinity_tests.exe')
    Compile-Native @((Join-Path $nativeSource 'bootstrap_patch_tests.cpp'), (Join-Path $nativeSource 'cpu_affinity.cpp'), '/Fe:bootstrap_patch_tests.exe')
    Compile-Native @((Join-Path $nativeSource 'visual_detail_tests.cpp'), (Join-Path $nativeSource 'cpu_affinity.cpp'), '/Fe:visual_detail_tests.exe')
    Compile-Native @((Join-Path $nativeSource 'lod_dissolve_tests.cpp'), '/Fe:lod_dissolve_tests.exe')
    Compile-Native @((Join-Path $nativeSource 'lod_dissolve_hook_tests.cpp'), (Join-Path $nativeSource 'cpu_affinity.cpp'), '/Fe:lod_dissolve_hook_tests.exe')
    Compile-Native @((Join-Path $nativeSource 'ground_level_tests.cpp'), (Join-Path $nativeSource 'cpu_affinity.cpp'), '/Fe:ground_level_tests.exe')
    Compile-Native @((Join-Path $nativeSource 'keep_props_tests.cpp'), (Join-Path $nativeSource 'cpu_affinity.cpp'), '/Fe:keep_props_tests.exe')
    Compile-Native @((Join-Path $nativeSource 'rock_shading_tests.cpp'), (Join-Path $nativeSource 'cpu_affinity.cpp'), '/Fe:rock_shading_tests.exe')
    Compile-Native @((Join-Path $nativeSource 'shadow_filter_tests.cpp'), (Join-Path $nativeSource 'cpu_affinity.cpp'), '/Fe:shadow_filter_tests.exe')
    Compile-Native @((Join-Path $nativeSource 'steam_profile_tests.cpp'), (Join-Path $nativeSource 'cpu_affinity.cpp'), '/Fe:steam_profile_tests.exe')
    if ($GameDirectory) { Compile-Native @((Join-Path $nativeSource 'game_directory_bridge_tests.cpp'), (Join-Path $nativeSource 'cpu_affinity.cpp'), '/Fe:game_directory_bridge_tests.exe') }
    Compile-Native @((Join-Path $nativeSource 'lobby_team_tests.cpp'), (Join-Path $nativeSource 'cpu_affinity.cpp'), '/Fe:lobby_team_tests.exe')
    Compile-Native @((Join-Path $nativeSource 'logistics_priority_tests.cpp'), (Join-Path $nativeSource 'cpu_affinity.cpp'), '/Fe:logistics_priority_tests.exe')
    Compile-Native (@('/LD', (Join-Path $nativeSource 'local_platform.cpp'), (Join-Path $nativeSource 'network_guard.cpp'),
        (Join-Path $nativeSource 'offline_bootstrap.cpp'), (Join-Path $nativeSource 'runtime_config.cpp'), (Join-Path $nativeSource 'cpu_affinity.cpp')) + $standaloneSources + @('/Fe:uplay_r1_loader.dll',
        '/link', "/DEF:$(Join-Path $nativeSource 'local_platform.def')", 'ws2_32.lib','winhttp.lib','shell32.lib','bcrypt.lib','crypt32.lib','iphlpapi.lib',
        '/DYNAMICBASE','/NXCOMPAT') + $(if ($PlatformIndependent) { '/EXPORT:WePlayInitializeStandalone=_WePlayInitializeStandalone@4' }))
} finally { Pop-Location }
Write-Output 'Built experimental x86 adapter and synthetic tests. No game was launched or installed.'
