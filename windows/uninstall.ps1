# mac-input-lite Windows 판 제거
$Here = Split-Path -Parent $MyInvocation.MyCommand.Path
& "$Here\gesturebtnctl.ps1" uninstall
& "$Here\keyswap.ps1" off
