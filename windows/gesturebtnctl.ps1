# GestureBtn (Windows) 관리: install | on | off | status | log | swap | circlezip | uninstall
param([Parameter(Position = 0)][string]$Cmd = "status")
$ErrorActionPreference = "Stop"
$Here   = Split-Path -Parent $MyInvocation.MyCommand.Path
$App    = Join-Path $env:LOCALAPPDATA "GestureBtn"
$Exe    = Join-Path $App "gesturebtn.exe"
$Log    = Join-Path $App "GestureBtn.log"
$RunKey = "HKCU:\Software\Microsoft\Windows\CurrentVersion\Run"

function Stop-It {
    Get-Process gesturebtn -ErrorAction SilentlyContinue | Where-Object { $_.Path -eq $Exe } | Stop-Process -Force
    Start-Sleep -Milliseconds 500
}
function Start-It { Start-Process -FilePath $Exe }
function Restart-It { Stop-It; Start-It }
function Toggle($file, $onMsg, $offMsg) {
    $p = Join-Path $App $file
    if (Test-Path $p) { Remove-Item $p; Write-Host $onMsg } else { New-Item -ItemType File $p | Out-Null; Write-Host $offMsg }
    Restart-It
}

switch ($Cmd) {
    "install" {
        $src = Join-Path $Here "gesturebtn.exe"
        if (-not (Test-Path $src)) { & cmd /c "`"$Here\build.cmd`""; }
        if (-not (Test-Path $src)) { throw "gesturebtn.exe 가 없습니다. build.cmd 로 빌드하거나 GitHub Release(windows-latest)에서 받아 이 폴더에 두세요." }
        New-Item -ItemType Directory -Force $App | Out-Null
        Stop-It
        Copy-Item $src $Exe -Force
        Set-ItemProperty -Path $RunKey -Name GestureBtn -Value "`"$Exe`""
        Start-It
        Write-Host "설치 완료. 로그인할 때 자동으로 실행됩니다."
    }
    "on"  { Set-ItemProperty -Path $RunKey -Name GestureBtn -Value "`"$Exe`""; Start-It; Write-Host "켜짐" }
    "off" { Remove-ItemProperty -Path $RunKey -Name GestureBtn -ErrorAction SilentlyContinue; Stop-It; Write-Host "꺼짐 (다시 켜려면: on)" }
    "swap"      { Toggle "swap-lr" "좌우 방향: 기본" "좌우 방향: 반대" }
    "circlezip" { Toggle "circlezip-off" "원 그리기 압축: 켜짐" "원 그리기 압축: 꺼짐" }
    "status" {
        $p = Get-Process gesturebtn -ErrorAction SilentlyContinue | Where-Object { $_.Path -eq $Exe }
        if ($p) { "실행 중 (pid $($p.Id), 메모리 $([math]::Round($p.WorkingSet64 / 1MB, 1))MB)" } else { "실행 안 됨" }
        if (Test-Path $Log) { Get-Content $Log -Tail 5 -Encoding UTF8 }
    }
    "log" { Get-Content $Log -Tail 30 -Encoding UTF8 }
    "uninstall" {
        Remove-ItemProperty -Path $RunKey -Name GestureBtn -ErrorAction SilentlyContinue
        Stop-It
        Remove-Item $App -Recurse -Force -ErrorAction SilentlyContinue
        Write-Host "제거 완료"
    }
    default { Write-Host "사용법: .\gesturebtnctl.ps1 install|on|off|status|log|swap|circlezip|uninstall"; exit 2 }
}
