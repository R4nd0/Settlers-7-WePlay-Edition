param([Parameter(Mandatory=$true)][string]$Directory)
# Compiles the shaders that native/remaster_effects.cpp names into
# remaster_shaders.h inside an x64 worker build. Entry points come from the
# source itself, so this list cannot differ from the passes. fxc must be on Path.
$ErrorActionPreference='Stop'
Push-Location $Directory
try{
    $sources=@{};foreach($file in 'remaster_ao.hlsl','remaster_look.hlsl'){$sources[$file]=[IO.File]::ReadAllText((Join-Path $PWD $file))}
    $entries=@([regex]::Matches([IO.File]::ReadAllText((Join-Path $PWD 'remaster_effects.cpp')),'STAGE\((\w+)\)') | ForEach-Object{$_.Groups[1].Value} | Where-Object{$_ -cne 'entry'} | Select-Object -Unique)
    if($entries.Count -lt 1){throw 'No remaster shader stages found.'}
    # Windows headers must precede the BYTE arrays; every user includes d3d12.h first.
    Set-Content -LiteralPath 'remaster_shaders.h' -Value '#pragma once' -Encoding ascii
    foreach($entry in $entries){
        $owner=@($sources.Keys | Where-Object{$sources[$_] -cmatch "\bvoid\s+$entry\s*\("});if($owner.Count -ne 1){throw "Shader entry $entry is not unique."}
        & fxc.exe /nologo /T cs_5_0 /O3 /WX /E $entry /Vn "g_$entry" /Fh "$entry.shader.h" $owner[0] | Out-Null;if($LASTEXITCODE){throw "Shader $entry failed."}
        Get-Content -LiteralPath "$entry.shader.h" | Where-Object{$_ -notmatch '^\s*//'} | Add-Content -LiteralPath 'remaster_shaders.h' -Encoding ascii
        Remove-Item -LiteralPath "$entry.shader.h"
    }
}finally{Pop-Location}
