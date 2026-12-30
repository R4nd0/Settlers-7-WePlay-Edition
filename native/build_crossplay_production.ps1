param([Parameter(Mandatory=$true)][string]$OutputDirectory)
$ErrorActionPreference='Stop'
$repo=[IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$work=[IO.Path]::GetFullPath((Join-Path $repo 'work'))+[IO.Path]::DirectorySeparatorChar
$out=[IO.Path]::GetFullPath($OutputDirectory)
if(-not $out.StartsWith($work,[StringComparison]::OrdinalIgnoreCase) -or (Test-Path -LiteralPath $out)){
    throw 'Use a fresh output directory under repository work'
}
$found=& "${env:ProgramFiles(x86)}/Microsoft Visual Studio/Installer/vswhere.exe" -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if(-not $found){throw 'Visual C++ x86 build tools are required'}
$setup=Join-Path $found 'VC/Auxiliary/Build/vcvarsall.bat'
$lines=& $env:ComSpec /d /c "call `"$setup`" x64_x86 >nul && set"
if($LASTEXITCODE){throw 'Toolchain initialization failed'}
foreach($line in $lines){
    $at=$line.IndexOf('=')
    if($at -gt 0){[Environment]::SetEnvironmentVariable($line.Substring(0,$at),$line.Substring($at+1),'Process')}
}
New-Item -ItemType Directory -Path $out | Out-Null
Push-Location $out
try{
    foreach($fixture in @('crossplay_session_config','crossplay_game_start','crossplay_ai_profile','crossplay_ai_preparation')){
        $sources=@((Join-Path $PSScriptRoot ($fixture+'_tests.cpp')))
        if($fixture -ne 'crossplay_session_config'){$sources+=(Join-Path $PSScriptRoot 'crossplay_participant.cpp')}
        & cl.exe /nologo /std:c++17 /EHsc /MT /W4 /WX /O2 @sources ('/Fe:'+$fixture+'_tests.exe') /link ws2_32.lib bcrypt.lib /DYNAMICBASE /NXCOMPAT
        if($LASTEXITCODE){throw ('Original AI/start fixture did not compile: '+$fixture)}
        & (Join-Path $out ($fixture+'_tests.exe'))
        if($LASTEXITCODE){throw ('Original AI/start fixture failed: '+$fixture)}
    }
    & cl.exe /nologo /std:c++17 /EHsc /MT /W4 /WX /O2 ('/I'+$PSScriptRoot) (Join-Path $PSScriptRoot 'crossplay_diag_tests.cpp') /Fe:crossplay_diag_tests.exe /link /DYNAMICBASE /NXCOMPAT
    if($LASTEXITCODE){throw 'Failure line fixture did not compile'}
    & (Join-Path $out 'crossplay_diag_tests.exe')
    if($LASTEXITCODE){throw 'Failure line fixture failed'}
    & cl.exe /nologo /std:c++17 /EHsc /MT /W4 /WX /O2 ('/I'+$PSScriptRoot) (Join-Path $PSScriptRoot 'crossplay_world_event_queue_tests.cpp') /Fe:crossplay_world_event_queue_tests.exe /link /DYNAMICBASE /NXCOMPAT
    if($LASTEXITCODE){throw 'Ordered world event fixture did not compile'}
    & (Join-Path $out 'crossplay_world_event_queue_tests.exe')
    if($LASTEXITCODE){throw 'Ordered world event fixture failed'}
    foreach($fixture in @('crossplay_gold_animal_movement_time','crossplay_gold_animal_path_points','crossplay_gold_workshop_angles','crossplay_gold_combat_rounding','crossplay_gold_walk_rounding','crossplay_gold_action_point_rounding')){
        & cl.exe /nologo /std:c++17 /EHsc /MT /W4 /WX /O2 /Oy- ('/I'+$PSScriptRoot) (Join-Path $PSScriptRoot ($fixture+'_tests.cpp')) ('/Fe:'+ $fixture+'_tests.exe') /link /DYNAMICBASE /NXCOMPAT
        if($LASTEXITCODE){throw "Gold parity bridge did not compile: $fixture"}
        & (Join-Path $out ($fixture+'_tests.exe'))
        if($LASTEXITCODE){throw "Gold parity bridge failed: $fixture"}
    }
    $runtimeSources=@('crossplay_production_runtime.cpp','crossplay_channel.cpp','crossplay_participant.cpp','crossplay_admission.cpp') | ForEach-Object {Join-Path $PSScriptRoot $_}
    & cl.exe /nologo /c /TC /O2 /MT /W3 (Join-Path $PSScriptRoot 'third_party/puff/puff.c') /Fo:crossplay_resume_puff.obj
    if($LASTEXITCODE){throw 'Crossplay saved archive inflater did not compile'}
    $runtimeSources+=(Join-Path $out 'crossplay_resume_puff.obj')
    & cl.exe /nologo /std:c++17 /EHsc /MT /W4 /WX /O2 /D_WINSOCK_DEPRECATED_NO_WARNINGS ('/I'+$PSScriptRoot) (Join-Path $PSScriptRoot 'crossplay_production_launch_tests.cpp') (Join-Path $PSScriptRoot 'crossplay_production_launch.cpp') (Join-Path $PSScriptRoot 'crossplay_production_context.cpp') @runtimeSources /Fe:crossplay_production_launch_tests.exe /link bcrypt.lib ws2_32.lib /DYNAMICBASE /NXCOMPAT
    if($LASTEXITCODE){throw 'Production launch contract fixture did not compile'}
    & (Join-Path $out 'crossplay_production_launch_tests.exe')
    if($LASTEXITCODE){throw 'Production launch contract fixture failed'}
    & cl.exe /nologo /std:c++17 /EHsc /MT /W4 /WX /O2 /D_WINSOCK_DEPRECATED_NO_WARNINGS /DS7_CROSSPLAY_ROOM_LOBBY ('/I'+$PSScriptRoot) (Join-Path $PSScriptRoot 'crossplay_late_bind_tests.cpp') (Join-Path $PSScriptRoot 'crossplay_production_launch.cpp') (Join-Path $PSScriptRoot 'crossplay_production_context.cpp') /Fe:crossplay_late_bind_tests.exe /link bcrypt.lib ws2_32.lib /DYNAMICBASE /NXCOMPAT
    if($LASTEXITCODE){throw 'Late room binding fixture did not compile'}
    & (Join-Path $out 'crossplay_late_bind_tests.exe')
    if($LASTEXITCODE){throw 'Late room binding fixture failed'}
    # Leaving a late-bound room and binding again: the detached room runtime with a modeled session dispatcher table and
    # the NEO entries modeled at their pinned low addresses, so the relocatable image stays away from them.
    & cl.exe /nologo /std:c++17 /EHsc /MT /W4 /WX /O2 /Oy- /D_WINSOCK_DEPRECATED_NO_WARNINGS /DS7_CROSSPLAY_ROOM_LOBBY /DS7_CROSSPLAY_ROOM_WORLD /DS7_LATE_UNBIND_TESTING /DS7_CROSSPLAY_LOGISTICS_TESTING /DS7_PRODUCTION_OBSERVER_TESTING ('/I'+$PSScriptRoot) (Join-Path $PSScriptRoot 'crossplay_late_unbind_tests.cpp') (Join-Path $PSScriptRoot 'crossplay_production_launch.cpp') (Join-Path $PSScriptRoot 'crossplay_production_context.cpp') @runtimeSources /Fe:crossplay_late_unbind_tests.exe /link bcrypt.lib ws2_32.lib /BASE:0x30000000 /DYNAMICBASE /NXCOMPAT
    if($LASTEXITCODE){throw 'Late room unbinding fixture did not compile'}
    # Windows places heaps and stacks at random low addresses; a new process gets a new layout (exit code 77 = occupied).
    for($attempt=0;$attempt -lt 200;++$attempt){
        & (Join-Path $out 'crossplay_late_unbind_tests.exe')
        if($LASTEXITCODE -ne 77){break}
    }
    if($LASTEXITCODE -eq 77){throw 'Late room unbinding fixture could not model its addresses in 200 processes'}
    if($LASTEXITCODE){throw 'Late room unbinding fixture failed'}
    & cl.exe /nologo /std:c++17 /EHsc /MT /W4 /WX /O2 /Oy- ('/I'+$PSScriptRoot) (Join-Path $PSScriptRoot 'crossplay_gold_resume_postload_tests.cpp') /Fe:crossplay_gold_resume_postload_tests.exe /link /DYNAMICBASE /NXCOMPAT
    if($LASTEXITCODE){throw 'Gold saved request policy/ABI fixture did not compile'}
    & (Join-Path $out 'crossplay_gold_resume_postload_tests.exe')
    if($LASTEXITCODE){throw 'Gold saved request policy/ABI fixture failed'}
    # Separate emulator-only guard image. NEVER execute a fixed high-base guard
    # image natively: its absolute original-game addresses are intentionally real.
    & cl.exe /nologo /std:c++17 /EHsc /MT /W4 /WX /O2 /Oy- ('/I'+$PSScriptRoot) (Join-Path $PSScriptRoot 'crossplay_gold_resume_postload_tests.cpp') /Fe:crossplay_gold_resume_guard_tests.exe /link /BASE:0x24000000 /FIXED /DYNAMICBASE:NO /NXCOMPAT
    if($LASTEXITCODE){throw 'Gold saved request original-code guard fixture did not compile'}
    & cl.exe /nologo /std:c++17 /EHsc /MT /W4 /WX /O2 (Join-Path $PSScriptRoot 'crossplay_production_gate_tests.cpp') /Fe:crossplay_production_gate_tests.exe /link /DYNAMICBASE /NXCOMPAT
    if($LASTEXITCODE){throw 'Production direct-load gate fixture did not compile'}
    & cl.exe /nologo /std:c++17 /EHsc /MT /W4 /WX /O2 /Oy- ('/I'+$PSScriptRoot) (Join-Path $PSScriptRoot 'crossplay_production_observer_tests.cpp') (Join-Path $PSScriptRoot 'crossplay_production_launch.cpp') (Join-Path $PSScriptRoot 'crossplay_production_context.cpp') /Fe:crossplay_production_observer_tests.exe /link bcrypt.lib /DYNAMICBASE /NXCOMPAT
    if($LASTEXITCODE){throw 'Production session observer fixture did not compile'}
    & (Join-Path $out 'crossplay_production_observer_tests.exe')
    if($LASTEXITCODE){throw 'Production session observer fixture failed'}
    & cl.exe /nologo /std:c++17 /EHsc /MT /W4 /WX /O2 /Oy- ('/I'+$PSScriptRoot) (Join-Path $PSScriptRoot 'crossplay_production_observer_tests.cpp') (Join-Path $PSScriptRoot 'crossplay_production_launch.cpp') (Join-Path $PSScriptRoot 'crossplay_production_context.cpp') /Fe:crossplay_production_observer_guard_tests.exe /link bcrypt.lib /BASE:0x24000000 /FIXED /DYNAMICBASE:NO /NXCOMPAT
    if($LASTEXITCODE){throw 'Production session observer emulator guard fixture did not compile'}
    & cl.exe /nologo /std:c++17 /EHsc /MT /W4 /WX /O2 /Oy- ('/I'+$PSScriptRoot) (Join-Path $PSScriptRoot 'crossplay_outgoing_observer_tests.cpp') /Fe:crossplay_outgoing_observer_tests.exe /link /DYNAMICBASE /NXCOMPAT
    if($LASTEXITCODE){throw 'Production outgoing observer fixture did not compile'}
    & (Join-Path $out 'crossplay_outgoing_observer_tests.exe')
    if($LASTEXITCODE){throw 'Production outgoing observer fixture failed'}
    & cl.exe /nologo /std:c++17 /EHsc /MT /W4 /WX /O2 /Oy- ('/I'+$PSScriptRoot) (Join-Path $PSScriptRoot 'crossplay_outgoing_observer_tests.cpp') /Fe:crossplay_outgoing_observer_guard_tests.exe /link /BASE:0x24000000 /FIXED /DYNAMICBASE:NO /NXCOMPAT
    if($LASTEXITCODE){throw 'Production outgoing observer emulator guard fixture did not compile'}
    foreach($fixture in @('crossplay_gold_local_observer','crossplay_gold_start_hold')){
        $source=Join-Path $PSScriptRoot ($fixture+'_tests.cpp')
        # Keep the relocatable test image and its initial heap away from the
        # modeled low game addresses. This is separate from the fixed oracle.
        & cl.exe /nologo /std:c++17 /EHsc /MT /W4 /WX /O2 /Oy- ('/I'+$PSScriptRoot) $source ('/Fe:'+ $fixture+'_runtime_tests.exe') /link /BASE:0x30000000 /DYNAMICBASE /NXCOMPAT
        if($LASTEXITCODE){throw "Gold bridge fixture did not compile: $fixture"}
        # Windows places heaps and stacks at random low addresses; a new process gets a new layout (exit code 77 =
        # modeled address occupied). An ABI fixture that did not run proves nothing, so it is started again.
        for($attempt=0;$attempt -lt 200;++$attempt){
            & (Join-Path $out ($fixture+'_runtime_tests.exe'))
            if($LASTEXITCODE -ne 77){break}
        }
        if($LASTEXITCODE -eq 77){throw "Gold bridge fixture could not model its addresses in 200 processes: $fixture"}
        if($LASTEXITCODE){throw "Gold bridge fixture failed: $fixture"}
        & cl.exe /nologo /std:c++17 /EHsc /MT /W4 /WX /O2 /Oy- ('/I'+$PSScriptRoot) $source ('/Fe:'+ $fixture+'_guard_tests.exe') /link /BASE:0x24000000 /FIXED /DYNAMICBASE:NO /NXCOMPAT
        if($LASTEXITCODE){throw "Gold bridge emulator guard fixture did not compile: $fixture"}
    }
    $configurationObserverSources=@('crossplay_production_observer_tests.cpp','crossplay_production_launch.cpp','crossplay_production_context.cpp') | ForEach-Object {Join-Path $PSScriptRoot $_}
    & cl.exe /nologo /std:c++17 /EHsc /MT /W4 /WX /O2 /Oy- /DS7_PRODUCTION_CONFIGURATION_OBSERVER_TESTING ('/I'+$PSScriptRoot) @configurationObserverSources /Fe:crossplay_configuration_observer_tests.exe /link bcrypt.lib /DYNAMICBASE /NXCOMPAT
    if($LASTEXITCODE){throw 'Production configuration consumer observer fixture did not compile'}
    & (Join-Path $out 'crossplay_configuration_observer_tests.exe')
    if($LASTEXITCODE){throw 'Production configuration consumer observer fixture failed'}
    & cl.exe /nologo /std:c++17 /EHsc /MT /W4 /WX /O2 /Oy- /DS7_PRODUCTION_CONFIGURATION_OBSERVER_TESTING ('/I'+$PSScriptRoot) @configurationObserverSources /Fe:crossplay_configuration_observer_guard_tests.exe /link bcrypt.lib /BASE:0x24000000 /FIXED /DYNAMICBASE:NO /NXCOMPAT
    if($LASTEXITCODE){throw 'Production configuration consumer emulator guard fixture did not compile'}
    & cl.exe /nologo /std:c++17 /EHsc /MT /W4 /WX /O2 ('/I'+$PSScriptRoot) (Join-Path $PSScriptRoot 'crossplay_configuration_receipt_tests.cpp') /Fe:crossplay_configuration_receipt_tests.exe /link /DYNAMICBASE /NXCOMPAT
    if($LASTEXITCODE){throw 'Production configuration receipt fixture did not compile'}
    & (Join-Path $out 'crossplay_configuration_receipt_tests.exe')
    if($LASTEXITCODE){throw 'Production configuration receipt fixture failed'}
    & cl.exe /nologo /std:c++17 /EHsc /MT /W4 /WX /O2 /Oy- ('/I'+$PSScriptRoot) (Join-Path $PSScriptRoot 'ui_rotation_engine_tests.cpp') /Fe:ui_rotation_engine_tests.exe /link bcrypt.lib /DYNAMICBASE /NXCOMPAT
    if($LASTEXITCODE){throw 'Interface rotation engine fixture did not compile'}
    & (Join-Path $out 'ui_rotation_engine_tests.exe')
    if($LASTEXITCODE){throw 'Interface rotation engine fixture failed'}
    $uiSources=@('crossplay_production_ui_tests.cpp','crossplay_production_launch.cpp','crossplay_production_context.cpp') | ForEach-Object {Join-Path $PSScriptRoot $_}
    & cl.exe /nologo /std:c++17 /EHsc /MT /W4 /WX /O2 /Oy- /D_WINSOCK_DEPRECATED_NO_WARNINGS ('/I'+$PSScriptRoot) @uiSources @runtimeSources /Fe:crossplay_production_ui_tests.exe /link bcrypt.lib ws2_32.lib /DYNAMICBASE /NXCOMPAT
    if($LASTEXITCODE){throw 'Production UI ABI fixture did not compile'}
    & (Join-Path $out 'crossplay_production_ui_tests.exe')
    if($LASTEXITCODE){throw 'Production UI ABI fixture failed'}
    & cl.exe /nologo /std:c++17 /EHsc /MT /W4 /WX /O2 /Oy- /D_WINSOCK_DEPRECATED_NO_WARNINGS ('/I'+$PSScriptRoot) @uiSources @runtimeSources /Fe:crossplay_production_ui_guard_tests.exe /link bcrypt.lib ws2_32.lib /BASE:0x24000000 /FIXED /DYNAMICBASE:NO /NXCOMPAT
    if($LASTEXITCODE){throw 'Production UI emulator guard fixture did not compile'}
    & cl.exe /nologo /std:c++17 /EHsc /MT /W4 /WX /O2 ('/I'+$PSScriptRoot) (Join-Path $PSScriptRoot 'crossplay_bootstrap_tests.cpp') /Fe:crossplay_bootstrap_tests.exe /link /DYNAMICBASE /NXCOMPAT
    if($LASTEXITCODE){throw 'Host bootstrap fixture did not compile'}
    & (Join-Path $out 'crossplay_bootstrap_tests.exe')
    if($LASTEXITCODE){throw 'Host bootstrap fixture failed'}
    & cl.exe /nologo /std:c++17 /EHsc /MT /W4 /WX /O2 ('/I'+$PSScriptRoot) (Join-Path $PSScriptRoot 'crossplay_neo_selection_tests.cpp') /Fe:crossplay_neo_selection_tests.exe /link /DYNAMICBASE /NXCOMPAT
    if($LASTEXITCODE){throw 'Fresh NEO selection fixture did not compile'}
    & (Join-Path $out 'crossplay_neo_selection_tests.exe')
    if($LASTEXITCODE){throw 'Fresh NEO selection fixture failed'}
    & cl.exe /nologo /std:c++17 /EHsc /MT /W4 /WX /O2 ('/I'+$PSScriptRoot) (Join-Path $PSScriptRoot 'crossplay_neutral_setup_tests.cpp') /Fe:crossplay_neutral_setup_tests.exe /link /DYNAMICBASE /NXCOMPAT /MANIFEST:EMBED "/MANIFESTUAC:level='asInvoker' uiAccess='false'"
    if($LASTEXITCODE){throw 'Original neutral setup fixture did not compile'}
    & (Join-Path $out 'crossplay_neutral_setup_tests.exe')
    if($LASTEXITCODE){throw 'Original neutral setup fixture failed'}
    & cl.exe /nologo /std:c++17 /EHsc /MT /W4 /WX /O2 ('/I'+$PSScriptRoot) (Join-Path $PSScriptRoot 'crossplay_neutral_setup_tests.cpp') /Fe:crossplay_neutral_setup_guard_tests.exe /link /BASE:0x24000000 /FIXED /DYNAMICBASE:NO /NXCOMPAT /MANIFEST:EMBED "/MANIFESTUAC:level='asInvoker' uiAccess='false'"
    if($LASTEXITCODE){throw 'Original neutral setup guard fixture did not compile'}
    & cl.exe /nologo /std:c++17 /EHsc /MT /W4 /WX /O2 ('/I'+$PSScriptRoot) (Join-Path $PSScriptRoot 'crossplay_history_claim_tests.cpp') /Fe:crossplay_history_claim_tests.exe /link /DYNAMICBASE /NXCOMPAT
    if($LASTEXITCODE){throw 'History preparation claim fixture did not compile'}
    & (Join-Path $out 'crossplay_history_claim_tests.exe')
    if($LASTEXITCODE){throw 'History preparation claim fixture failed'}
    & cl.exe /nologo /std:c++17 /EHsc /MT /W4 /WX /O2 ('/I'+$PSScriptRoot) (Join-Path $PSScriptRoot 'crossplay_history_claim_tests.cpp') /Fe:crossplay_history_claim_guard_tests.exe /link /BASE:0x24000000 /FIXED /DYNAMICBASE:NO /NXCOMPAT
    if($LASTEXITCODE){throw 'History preparation claim emulator guard fixture did not compile'}
    & cl.exe /nologo /std:c++17 /EHsc /MT /W4 /WX /O2 ('/I'+$PSScriptRoot) (Join-Path $PSScriptRoot 'crossplay_history_choices_tests.cpp') (Join-Path $PSScriptRoot 'crossplay_participant.cpp') /Fe:crossplay_history_choices_tests.exe /link ws2_32.lib bcrypt.lib /DYNAMICBASE /NXCOMPAT
    if($LASTEXITCODE){throw 'History actual choice observation fixture did not compile'}
    & (Join-Path $out 'crossplay_history_choices_tests.exe')
    if($LASTEXITCODE){throw 'History actual choice observation fixture failed'}
    & cl.exe /nologo /std:c++17 /EHsc /MT /W4 /WX /O2 ('/I'+$PSScriptRoot) (Join-Path $PSScriptRoot 'crossplay_history_choices_tests.cpp') (Join-Path $PSScriptRoot 'crossplay_participant.cpp') /Fe:crossplay_history_choices_guard_tests.exe /link ws2_32.lib bcrypt.lib /BASE:0x24000000 /FIXED /DYNAMICBASE:NO /NXCOMPAT
    if($LASTEXITCODE){throw 'History actual choice emulator guard fixture did not compile'}
    & cl.exe /nologo /std:c++17 /EHsc /MT /W4 /WX /O2 ('/I'+$PSScriptRoot) (Join-Path $PSScriptRoot 'crossplay_gold_host_choices_tests.cpp') /Fe:crossplay_gold_host_choices_tests.exe /link /DYNAMICBASE /NXCOMPAT
    if($LASTEXITCODE){throw 'Gold host choice fixture did not compile'}
    & (Join-Path $out 'crossplay_gold_host_choices_tests.exe')
    if($LASTEXITCODE){throw 'Gold host choice fixture failed'}
    & cl.exe /nologo /std:c++17 /EHsc /MT /W4 /WX /O2 ('/I'+$PSScriptRoot) (Join-Path $PSScriptRoot 'crossplay_gold_host_choices_tests.cpp') /Fe:crossplay_gold_host_choices_guard_tests.exe /link /BASE:0x24000000 /FIXED /DYNAMICBASE:NO /NXCOMPAT
    if($LASTEXITCODE){throw 'Gold host choice emulator guard fixture did not compile'}
}finally{Pop-Location}
Write-Output 'Production handoff fixtures passed. No adapter was deployed or game started.'
