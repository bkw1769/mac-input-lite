# mac-input-lite — Windows 판

macOS 판과 같은 기능을 Windows 에서 씁니다. Windows 10 (1803 이상) / 11.

| 도구 | 하는 일 | 상주 |
|---|---|---|
| **gesturebtn.exe** | Logitech 엄지 제스처 버튼 + 원 그리기 압축 | 실행 파일 1개 |
| **keyswap.ps1** | 오른쪽 Alt → 한/영 | 없음 (Windows 기본 Scancode Map) |

## 엄지 제스처 버튼

| 동작 | 결과 |
|---|---|
| 누른 채 왼쪽·오른쪽 | 가상 데스크톱 전환 (Ctrl+Win+←/→) |
| 누른 채 위로 | 작업 보기 (Win+Tab) |
| 누른 채 아래로 | 바탕 화면 보기 (Win+D) |
| 클릭 | 작업 보기 (Win+Tab) |

- macOS 판과 같은 HID++ 방식입니다. **Bluetooth 로 직접 연결**된 MX Master 2S/3/3S 등에서 동작합니다(Logi Bolt·Unifying 수신기는 아직 안 됨).
- **Logi Options+ 와 함께 쓰면 안 됩니다.** 먼저 Options+ 를 지우거나 끄세요.
- 좌우가 반대로 느껴지면 `.\gesturebtnctl.ps1 swap`.
- 관리자 권한으로 실행된 창이 맨 앞에 있을 때는 Windows 보안 규칙 때문에 단축키가 전달되지 않습니다.

## 원 그리기 압축

탐색기나 바탕 화면에서 파일을 **끌면서 원을 두 바퀴** 그리면, 손에 든 파일이 **zip 으로 바뀝니다.**
그대로 원하는 곳에 놓으면 거기에 zip 이 생깁니다. 원본은 그대로 남습니다.

- "띵" 소리 → 탐색기 끌기를 취소하고 zip 을 만든 뒤 → 커서에 zip 이 붙어 따라옵니다. 버튼은 계속 누르고 있으면 됩니다.
- 이름은 탐색기의 "ZIP 파일로 압축" 과 같습니다(`보고서.docx` → `보고서.zip`). 여러 개를 끌면 첫 파일 이름을 씁니다.
- zip 은 놓기 전에 만듭니다. 큰 파일은 커서에 zip 이 붙기까지 잠깐 걸립니다. 그 사이 버튼을 놓으면 취소됩니다.
- Windows 기본 `tar.exe` 로 압축합니다(한글 파일 이름은 UTF-8 로 저장).
- 끄고 켜기: `.\gesturebtnctl.ps1 circlezip`

## 한/영 (keyswap.ps1)

macOS 판의 "오른쪽 Command → 한/영" 에 해당합니다. MX Keys 의 오른쪽 `alt/cmd` 키가 Windows 에서는 오른쪽 Alt 입니다.

- macOS 판의 왼쪽 Command ↔ Control 맞바꿈은 Windows 에서는 필요 없습니다. Windows 는 원래 구석 키(Ctrl)로 복사·붙여넣기를 하므로 macOS 판을 쓴 손 모양과 같습니다.
- 관리자 권한이 필요하고 **재부팅해야 적용**됩니다. 기존에 다른 Scancode Map 이 있으면 `Scancode Map.backup` 에 보관합니다.

## 설치

1. 이 저장소를 받습니다(`git clone` 또는 GitHub 에서 ZIP 다운로드).
2. `gesturebtn.exe` 를 준비합니다. 둘 중 하나:
   - GitHub 저장소의 **Releases → windows-latest** 에서 `gesturebtn.exe` 를 받아 `windows` 폴더에 둡니다(main 에 올라올 때마다 자동으로 다시 빌드됨).
   - 또는 Visual Studio Build Tools(C++) 가 있으면 `windows\build.cmd` 로 직접 빌드합니다.
3. PowerShell 에서:

```powershell
cd mac-input-lite\windows
powershell -ExecutionPolicy Bypass -File .\install.ps1            # 둘 다
powershell -ExecutionPolicy Bypass -File .\install.ps1 gesturebtn # 하나만
```

- gesturebtn 은 `%LOCALAPPDATA%\GestureBtn\` 에 복사되고, 로그인할 때 자동으로 실행됩니다(HKCU Run). 별도 권한 설정은 필요 없습니다.
- 처음 실행하면 SmartScreen 이 "알 수 없는 게시자" 경고를 띄울 수 있습니다(서명 안 된 실행 파일). *추가 정보 → 실행* 을 누르세요.

## 관리

```powershell
.\gesturebtnctl.ps1 status | log | on | off | swap | circlezip | uninstall
.\keyswap.ps1 status | on | off
.\uninstall.ps1      # 둘 다 제거
```

로그: `%LOCALAPPDATA%\GestureBtn\GestureBtn.log`. 상세 기록이 필요하면 그 폴더에 `debug` 라는 빈 파일을 만들고 다시 시작하세요.

## 확인 상태

- GitHub Actions(windows-latest)에서 빌드되는 것까지 확인했습니다.
- **실제 Windows PC 에서의 동작은 아직 확인하지 못했습니다.** 안 되는 부분은 로그와 함께 알려 주세요.
