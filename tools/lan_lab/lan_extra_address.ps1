<#
Lab only: add ONE extra IPv4 address to the adapter that carries the default route (same subnet as its main
address) so two LAN participants can run on this PC, and remove exactly that address again.

  Add:     powershell -File lan_extra_address.ps1 -Action Add    -StateFile <path>   (elevated)
  Remove:  powershell -File lan_extra_address.ps1 -Action Remove -StateFile <path>   (elevated)

The state file (kept outside the repository, e.g. in the lab folder) records the adapter index, the main address and the
added address so Remove touches nothing else. Remove verifies the address is gone and exits non-zero otherwise.
Nothing is written to the repository; no address is printed to a file in it.
#>
param(
    [Parameter(Mandatory = $true)][ValidateSet('Add', 'Remove')][string]$Action,
    [Parameter(Mandatory = $true)][string]$StateFile,
    [string]$Address
)
$ErrorActionPreference = 'Stop'
$principal = New-Object Security.Principal.WindowsPrincipal([Security.Principal.WindowsIdentity]::GetCurrent())
if (-not $principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) {
    Write-Error 'Needs an elevated PowerShell (UAC).'
    exit 2
}

function Test-Present([int]$Index, [string]$Ip) {
    return [bool](Get-NetIPAddress -InterfaceIndex $Index -AddressFamily IPv4 -ErrorAction SilentlyContinue |
        Where-Object { $_.IPAddress -eq $Ip })
}

if ($Action -eq 'Add') {
    if (Test-Path -LiteralPath $StateFile) { Write-Error 'State file exists: remove the old address first.'; exit 3 }
    $route = Get-NetRoute -DestinationPrefix '0.0.0.0/0' -AddressFamily IPv4 | Sort-Object RouteMetric | Select-Object -First 1
    if (-not $route) { Write-Error 'No default route.'; exit 4 }
    $index = [int]$route.InterfaceIndex
    $main = Get-NetIPAddress -InterfaceIndex $index -AddressFamily IPv4 | Where-Object { $_.PrefixOrigin -ne 'WellKnown' } | Select-Object -First 1
    if (-not $main) { Write-Error 'No IPv4 address on the default adapter.'; exit 4 }
    $prefix = [int]$main.PrefixLength
    if ($prefix -lt 16 -or $prefix -gt 29) { Write-Error 'Unsupported prefix length.'; exit 4 }
    $octets = [Net.IPAddress]::Parse($main.IPAddress).GetAddressBytes()
    if (-not $Address) {
        # Highest free host address of the same /24 block (above the usual DHCP pool), never the main address.
        foreach ($last in 250..200) {
            $candidate = '{0}.{1}.{2}.{3}' -f $octets[0], $octets[1], $octets[2], $last
            if ($candidate -eq $main.IPAddress) { continue }
            if (-not (Test-Connection -ComputerName $candidate -Count 1 -Quiet)) { $Address = $candidate; break }
        }
    }
    if (-not $Address) { Write-Error 'No free address found.'; exit 5 }
    $parsed = [Net.IPAddress]::Parse($Address).GetAddressBytes()
    if ($parsed[0] -ne $octets[0] -or $parsed[1] -ne $octets[1] -or $parsed[2] -ne $octets[2] -or $Address -eq $main.IPAddress) {
        Write-Error 'The extra address must share the main address /24 and differ from it.'; exit 5
    }
    if (Test-Present $index $Address) { Write-Error 'Address already present; refusing to adopt it.'; exit 3 }
    # SkipAsSource false: the participant binds to it explicitly; PolicyStore ActiveStore keeps it non-persistent.
    New-NetIPAddress -InterfaceIndex $index -IPAddress $Address -PrefixLength $prefix -AddressFamily IPv4 -PolicyStore ActiveStore | Out-Null
    if (-not (Test-Present $index $Address)) { Write-Error 'The address was not added.'; exit 6 }
    @{interface_index = $index; main = $main.IPAddress; address = $Address; prefix = $prefix} |
        ConvertTo-Json -Compress | Set-Content -LiteralPath $StateFile -Encoding ASCII
    Write-Host ('Added extra address to adapter ' + $index + ' (state: ' + $StateFile + ')')
    Write-Host $Address
    exit 0
}

if (-not (Test-Path -LiteralPath $StateFile)) { Write-Error 'No state file: nothing recorded to remove.'; exit 3 }
$state = Get-Content -LiteralPath $StateFile -Raw | ConvertFrom-Json
$index = [int]$state.interface_index
if (Test-Present $index $state.address) {
    Remove-NetIPAddress -InterfaceIndex $index -IPAddress $state.address -Confirm:$false
}
if (Test-Present $index $state.address) { Write-Error 'The extra address is still present.'; exit 7 }
if (-not (Test-Present $index $state.main)) { Write-Error 'The main address is missing: check the adapter.'; exit 8 }
Remove-Item -LiteralPath $StateFile
Write-Host 'Extra address removed and verified gone; main address untouched.'
exit 0
