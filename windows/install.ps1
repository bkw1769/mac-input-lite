# mac-input-lite Windows 판 설치
# 사용법: powershell -ExecutionPolicy Bypass -File .\install.ps1 [all|gesturebtn|keyswap]
param([Parameter(Position = 0)][string]$What = "all")
$Here = Split-Path -Parent $MyInvocation.MyCommand.Path
if ($What -in "all", "gesturebtn") { & "$Here\gesturebtnctl.ps1" install }
if ($What -in "all", "keyswap")    { & "$Here\keyswap.ps1" on }
