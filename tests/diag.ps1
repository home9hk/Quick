param([string]$New, [string]$Lister, [string]$Tag, [string]$Old)
function Dump($t) {
  $e = @(& $Lister | sls 'enabled .*68229EE9' | % { ($_ -split '\s+')[1] }); $ly = @(& $Lister | sls layout | % { ($_ -split '\s+')[1].Substring(8) })
  $so = @(reg query 'HKCU\Software\Microsoft\CTF\SortOrder\AssemblyItem' /s 2>$null | sls 'CLSID.*68229EE9').Count
  Write-Host "=== $t | enabled: $($e -join ',') | layouts: $($ly -join ',') | sortorder: $so | list: $((Get-WinUserLanguageList | % { $_.LanguageTag + ' ' + ($_.InputMethodTips -replace '\{CDE.*','' -join '+') }) -join ' ; ')" }
function Un { Start-Process "${env:ProgramFiles(x86)}\QuickIME\Uninstall.exe" '/S' -Wait; sleep 6 }
$l = New-WinUserLanguageList en-GB
foreach ($t in $Tag -split ',') { $l.Add($t) }
Set-WinUserLanguageList $l -Force 3>$null; sleep 2
Dump 'before'
Start-Process $New '/S' -Wait; sleep 3; Dump 'new, fresh install'
Start-Process $New '/S' -Wait; sleep 3; Dump 'new, reinstall'
Un; Dump 'uninstalled'
Start-Process $Old '/S' -Wait; sleep 3; Dump '4.0.2'
Start-Process $New '/S' -Wait; sleep 3; Dump 'upgraded from 4.0.2'
Un; Dump 'uninstalled'
Start-Process $Old '/S' -Wait; sleep 3
$l = Get-WinUserLanguageList; foreach ($x in $l) { @($x.InputMethodTips | ? { $_ -match '68229EE9' }) | % { [void]$x.InputMethodTips.Remove($_) } }
Set-WinUserLanguageList $l -Force 3>$null; sleep 2; Dump '4.0.2, one deleted by hand'
Start-Process $New '/S' -Wait; sleep 3; Dump 'upgraded after that'
Un; Dump 'uninstalled'
exit 0
