param([Parameter(Mandatory=$true)][string]$OutputDirectory,[Parameter(Mandatory=$true)][string]$ProgramsDirectory,[string]$SourcesFile)
$ErrorActionPreference='Stop'
$repository=[IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$output=[IO.Path]::GetFullPath($OutputDirectory)
$programs=[IO.Path]::GetFullPath($ProgramsDirectory)
$privateRoot=(Join-Path $repository 'work')+[IO.Path]::DirectorySeparatorChar
if(!$output.StartsWith($privateRoot,[StringComparison]::OrdinalIgnoreCase) -or (Test-Path -LiteralPath $output)){throw 'Use a fresh reactive build below work/.'}
if(!$programs.StartsWith($privateRoot,[StringComparison]::OrdinalIgnoreCase)){throw 'Use private shader programs below work/.'}
$originals=@(Get-ChildItem -LiteralPath $programs -Filter '*.original.private.bin')
if(!$originals.Count){throw 'No shader programs provided.'}
$names=@('on12_reactive_program.h','on12_reactive_program_fixture.cpp','on12_pose_bindings.h','on12_pose_history.h')
if($SourcesFile){$SourcesFile=[IO.Path]::GetFullPath($SourcesFile);if(!$SourcesFile.StartsWith($privateRoot,[StringComparison]::OrdinalIgnoreCase)){throw 'Use private source roles below work/.'};$names+=@('on12_reactive_sources.h','on12_reactive_sources_fixture.cpp','on12_motion_assets.h','water_on12_identity.h')}
$files=@{}
New-Item -ItemType Directory -Path $output | Out-Null
foreach($name in $names){$path=Join-Path $PSScriptRoot $name;$files[$name]=(Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash.ToLowerInvariant();Copy-Item -LiteralPath $path -Destination $output}
$finder=Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio/Installer/vswhere.exe'
$installation=& $finder -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if(!$installation){throw 'Visual Studio C++ Build Tools are required.'}
$setup=Join-Path $installation 'VC/Auxiliary/Build/vcvarsall.bat'
$lines=& $env:ComSpec /d /c "call `"$setup`" x64_x86 >nul && set"
if($LASTEXITCODE){throw 'Cannot initialize the x86 compiler.'}
foreach($line in $lines){$at=$line.IndexOf('=');if($at -gt 0){[Environment]::SetEnvironmentVariable($line.Substring(0,$at),$line.Substring($at+1),'Process')}}
Push-Location $output
try {
    & cl.exe /nologo /std:c++17 /EHsc /MT /W4 /WX /O2 on12_reactive_program_fixture.cpp /Fe:on12_reactive_program_fixture.exe /link bcrypt.lib /DYNAMICBASE /NXCOMPAT /Brepro
    if($LASTEXITCODE){throw 'Reactive shader CPU fixture compile failed.'}
    $rows=@()
    foreach($original in $originals){
        $expected=$original.FullName.Replace('.original.private.bin','.coverage.private.bin')
        $result=& .\on12_reactive_program_fixture.exe $original.FullName $expected
        if($LASTEXITCODE){throw "Reactive shader fixture failed for $($original.Name)."}
        $rows+=@{key=$original.Name.Replace('.original.private.bin','');result=($result | ConvertFrom-Json);original_sha256=(Get-FileHash -LiteralPath $original.FullName -Algorithm SHA256).Hash.ToLowerInvariant();coverage_sha256=(Get-FileHash -LiteralPath $expected -Algorithm SHA256).Hash.ToLowerInvariant()}
        $zeroExpected=$original.FullName.Replace('.original.private.bin','.zero-alpha.private.bin')
        if(Test-Path -LiteralPath $zeroExpected){
            $zeroResult=& .\on12_reactive_program_fixture.exe $original.FullName $zeroExpected zero-alpha
            if($LASTEXITCODE){throw "Zero-alpha reactive shader fixture failed for $($original.Name)."}
            $rows+=@{key=$original.Name.Replace('.original.private.bin','')+'-zero-alpha';result=($zeroResult | ConvertFrom-Json);original_sha256=(Get-FileHash -LiteralPath $original.FullName -Algorithm SHA256).Hash.ToLowerInvariant();coverage_sha256=(Get-FileHash -LiteralPath $zeroExpected -Algorithm SHA256).Hash.ToLowerInvariant()}
        }
    }
    $sourcesResult=$null
    if($SourcesFile){
        & cl.exe /nologo /std:c++17 /EHsc /MT /W4 /WX /O2 on12_reactive_sources_fixture.cpp /Fe:on12_reactive_sources_fixture.exe /link bcrypt.lib /DYNAMICBASE /NXCOMPAT /Brepro
        if($LASTEXITCODE){throw 'Reactive source selection fixture compile failed.'}
        $sourcesResult=& .\on12_reactive_sources_fixture.exe $SourcesFile
        if($LASTEXITCODE){throw 'Reactive source selection CPU fixture failed.'}
        $sourcesResult=$sourcesResult | ConvertFrom-Json
    }
    foreach($name in $names){if((Get-FileHash -LiteralPath (Join-Path $PSScriptRoot $name) -Algorithm SHA256).Hash.ToLowerInvariant() -ne $files[$name]){throw 'Reactive source changed during compilation.'}}
    @{format='s7-on12-reactive-program-cpu-v1';passed=$true;cpu_only=$true;reactive_qualified=$false;programs=$rows;source_selection=$sourcesResult;files=$files} | ConvertTo-Json -Depth 6 | Set-Content -LiteralPath 'result.private.json' -Encoding utf8
    Write-Output "Reactive CPU fixture passed for $($rows.Count) shader programs. GPU qualification is pending."
}finally{Pop-Location}
