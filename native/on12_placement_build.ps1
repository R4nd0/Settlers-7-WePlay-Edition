param([Parameter(Mandatory=$true)][string]$OutputDirectory,[Parameter(Mandatory=$true)][string]$ProgramsDirectory)
$ErrorActionPreference='Stop'
$repository=[IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'));$output=[IO.Path]::GetFullPath($OutputDirectory);$programs=[IO.Path]::GetFullPath($ProgramsDirectory)
$privateRoot=(Join-Path $repository 'work')+[IO.Path]::DirectorySeparatorChar
if(!$output.StartsWith($privateRoot,[StringComparison]::OrdinalIgnoreCase) -or (Test-Path -LiteralPath $output) -or !$programs.StartsWith($privateRoot,[StringComparison]::OrdinalIgnoreCase)){throw 'Use a fresh build and private programs below work/.'}
$names=@('on12_placement_bindings.h','on12_placement_bindings_fixture.cpp','on12_pose_bindings.h','on12_pose_history.h','on12_pose_history_fixture.cpp');$files=@{}
New-Item -ItemType Directory -Path $output | Out-Null
foreach($name in $names){$path=Join-Path $PSScriptRoot $name;$files[$name]=(Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash.ToLowerInvariant();Copy-Item -LiteralPath $path -Destination $output}
$finder=Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio/Installer/vswhere.exe'
$installation=& $finder -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if(!$installation){throw 'Visual Studio C++ Build Tools are required.'}
$setup=Join-Path $installation 'VC/Auxiliary/Build/vcvarsall.bat';$lines=& $env:ComSpec /d /c "call `"$setup`" x64_x86 >nul && set"
if($LASTEXITCODE){throw 'Cannot initialize the x86 compiler.'}
foreach($line in $lines){$at=$line.IndexOf('=');if($at -gt 0){[Environment]::SetEnvironmentVariable($line.Substring(0,$at),$line.Substring($at+1),'Process')}}
Push-Location $output
try {
    & cl.exe /nologo /std:c++17 /EHsc /MT /W4 /WX /O2 on12_pose_history_fixture.cpp /Fe:on12_pose_history_fixture.exe /link /DYNAMICBASE /NXCOMPAT /Brepro
    if($LASTEXITCODE){throw 'Pose history fixture compile failed.'}
    $history=& .\on12_pose_history_fixture.exe;if($LASTEXITCODE){throw 'Pose history CPU fixture failed.'}
    & cl.exe /nologo /std:c++17 /EHsc /MT /W4 /WX /O2 on12_placement_bindings_fixture.cpp /Fe:on12_placement_bindings_fixture.exe /link /DYNAMICBASE /NXCOMPAT /Brepro
    if($LASTEXITCODE){throw 'Placement binding fixture compile failed.'}
    $synthetic=& .\on12_placement_bindings_fixture.exe;if($LASTEXITCODE){throw 'Placement identity CPU fixture failed.'}
    $rows=@();$originals=@(Get-ChildItem -LiteralPath $programs -Filter '*.original.private.bin');if(!$originals.Count){throw 'No private shader programs provided.'}
    foreach($original in $originals){$expected=$original.FullName.Replace('.original.private.bin','.placement-mask.private.bin')
        $result=& .\on12_placement_bindings_fixture.exe $original.FullName $expected;if($LASTEXITCODE){throw "Placement parser failed for $($original.Name)."}
        $rows+=@{key=$original.Name.Replace('.original.private.bin','');result=($result | ConvertFrom-Json);original_sha256=(Get-FileHash -LiteralPath $original.FullName -Algorithm SHA256).Hash.ToLowerInvariant();expected_sha256=(Get-FileHash -LiteralPath $expected -Algorithm SHA256).Hash.ToLowerInvariant()}}
    foreach($name in $names){if((Get-FileHash -LiteralPath (Join-Path $PSScriptRoot $name) -Algorithm SHA256).Hash.ToLowerInvariant() -ne $files[$name]){throw 'Placement sources changed during compilation.'}}
    @{format='s7-on12-placement-cpu-v1';passed=$true;cpu_only=$true;history=($history | ConvertFrom-Json);synthetic=($synthetic | ConvertFrom-Json);programs=$rows;files=$files;game_taa_enabled=$false} | ConvertTo-Json -Depth 6 | Set-Content -LiteralPath 'result.private.json' -Encoding utf8
    Write-Output "Placement CPU fixture passed for $($rows.Count) real programs. GPU/game qualification is pending."
}finally{Pop-Location}
