param([string]$Setup, [string]$Lister, [string]$Tag, [string]$Second)
$ms = '0C04:{531FDEBF-9B4C-4A43-A2AA-960E8FCDC732}{6024B45F-5C54-11D4-B921-0080C882687E}'
function Dump($t) {
  Write-Host "=== $t"
  Get-WinUserLanguageList | % { Write-Host "  $($_.LanguageTag): $($_.InputMethodTips -join ' | ')" }
  & $Lister | sls '68229EE9|531FDEBF|layout|error' | % { Write-Host "  $_" }
  foreach ($k in 'HKCU\Software\Microsoft\CTF\TIP','HKCU\Software\Microsoft\CTF\SortOrder\AssemblyItem','HKCU\Control Panel\International\User Profile','HKCU\Keyboard Layout\Preload') {
    reg query $k /s 2>$null | sls -Context 3,4 '68229EE9' | % { Write-Host "  [$k] $_" } }
}
$l = New-WinUserLanguageList $Tag
$l[0].InputMethodTips.Clear(); $l[0].InputMethodTips.Add($ms)
$l.Add($Second); Set-WinUserLanguageList $l -Force; sleep 2
Dump 'before'
$d = "${env:ProgramFiles(x86)}\QuickIME"
Start-Process $Setup '/S' -Wait; sleep 3
Dump 'after install'
Start-Process $Setup '/S' -Wait; sleep 3
Dump 'after second install'
Set-WinUserLanguageList (Get-WinUserLanguageList) -Force; sleep 2
Dump 'after list rewritten by settings'
exit 0
