# mac-input-lite

[English](README.en.md)

Karabiner-Elements 와 Logi Options+ 대신 쓰는 아주 작은 macOS 키보드·마우스 도구 2개입니다.
**Windows 판**은 [`windows/`](windows/README.md) 에 있습니다.
소스 파일 몇 개로 되어 있고, 의존성은 Xcode Command Line Tools 뿐입니다.

| 도구 | 하는 일 | 메모리 | 대체 대상 (메모리) |
|---|---|---|---|
| **keyswap** | 키 재배치 | 평소 0MB (3초 실행 후 종료) | Karabiner-Elements (약 117MB) |
| **gesturebtn** | Logitech 마우스 엄지 제스처 버튼 + 원 그리기 압축 | 약 9~16MB 상주 (원 그리기 압축을 끄면 약 3MB) | Logi Options+ (약 90~120MB) |

## keyswap — 키 재배치

| 누른 키 | 바뀐 키 |
|---|---|
| 왼쪽 Command | 왼쪽 Control |
| 왼쪽 Control | 왼쪽 Command |
| 오른쪽 Command | F18 (한/영 전환용) |

- macOS 기본 기능(`hidutil` 과 같은 `UserKeyMapping`)으로 키보드마다 매핑을 걸고 바로 종료합니다.
- 매핑은 키보드가 다시 연결되거나 재부팅하면 사라집니다. 그래서 LaunchAgent 가 **로그인할 때 / 키보드가 연결될 때 / 잠자기·깨우기 때** 다시 실행합니다.
- 모든 키보드에 적용합니다(내장 키보드 포함). Karabiner 가상 키보드는 건너뛰므로 Karabiner 와 같이 켜져 있어도 키가 두 번 바뀌지 않습니다.
- 매핑을 바꾸려면 `keyswap/keyswap.c` 의 `MAP` 표를 고치세요. 값은 HID 키 코드입니다(`0x700000000 | usage`, 예: 왼쪽 Command `0xE3`, F18 `0x6D`).
- F18 로 한/영을 바꾸려면 시스템 설정 → 키보드 → 키보드 단축키 → 입력 소스 에서 "이전 입력 소스 선택"에 F18 을 지정하세요.

## gesturebtn — 엄지 제스처 버튼

| 동작 | 결과 |
|---|---|
| 누른 채 왼쪽·오른쪽으로 이동 | 데스크톱 전환 (Ctrl+←/→) |
| 누른 채 위로 이동 | Mission Control |
| 누른 채 아래로 이동 | 앱 Exposé |
| 클릭 | Mission Control |

- Logitech HID++ 2.0 의 REPROG_CONTROLS_V4(0x1B04)로 제스처 버튼(CID 0x00C3)을 넘겨받습니다. Options+ 와 같은 방식입니다.
- 버튼을 누르고 있는 동안 커서는 멈추고, 이동량이 이 프로그램으로 옵니다. 누른 직후 30ms 동안의 이동량(누르기 전 움직임·누를 때 밀림)은 무시해서 방향이 엇나가지 않게 합니다.
- **Bluetooth 로 직접 연결**된 Logitech 마우스 중 제스처 버튼이 있는 것(MX Master 2S/3/3S 등)에서 동작합니다. Logi Bolt·Unifying 수신기 연결은 아직 지원하지 않습니다.
- 다시 연결될 때, 깨어날 때, 그리고 60초마다 설정이 풀리지 않았는지 확인해 다시 겁니다.
- 연달아 넘긴 전환은 0.8초 간격으로 순서대로 실행하고(애니메이션 중 macOS 가 버리는 것을 막음), 대기는 1개까지만 둡니다.
- 좌우 데스크톱 방향이 반대로 느껴지면 `gesturebtn/gesturebtnctl swap` 을 실행하세요.
- **Logi Options+ 와 함께 쓰면 안 됩니다.** 둘이 같은 버튼을 서로 가져가려고 합니다.

### 원 그리기 압축 (gesturebtn 에 포함)

파일을 **끌면서 원을 두 바퀴** 그리면, 손에 든 파일이 그 자리에서 **zip 으로 바뀝니다.**
그대로 원하는 곳에 놓으면 거기에 zip 이 생깁니다. 원본은 원래 자리에 그대로 남습니다.

1. 파일(여러 개도 됨)을 누른 채 원을 두 바퀴 그립니다(2초 안, 너무 작은 원은 무시). "틱" 소리가 납니다.
2. 커서에 zip 아이콘이 붙어 따라옵니다. 버튼은 계속 누르고 있으면 됩니다.
3. 폴더나 바탕화면에 놓으면 zip 이 만들어지고 "딩" 소리가 납니다. Esc 를 누르거나 놓을 수 없는 곳에 놓으면 아무것도 만들지 않습니다.

- 파일 하나는 `이름.zip`, 여러 개는 `Archive.zip` 으로 Finder 의 "압축" 과 같은 형식입니다(같은 폴더에 있는 것만 함께 묶음).
- 파일을 끌 때만 동작합니다. 영역 선택·창 이동·글자 끌기에서 원을 그려도 무시합니다.
- Logitech 마우스가 없어도(트랙패드·다른 마우스) 동작합니다. 권한은 gesturebtn 과 같은 2개면 됩니다.
- 끄고 켜기: `./gesturebtn/gesturebtnctl circlezip`
- 큰 파일은 zip 을 다 만든 뒤 커서에 붙으므로 잠깐 걸립니다. 그동안 버튼을 계속 누르고 있으세요.
- 동작 방식: 끌기 이벤트를 엿들어 회전량을 더하고, Finder 끌기를 Esc 로 취소한 뒤 임시 폴더에 zip 을 `ditto`/`zip` 으로 미리 만듭니다. 커서 밑 투명한 창이 버튼을 넘겨받아 그 zip 파일로 새 끌기를 시작하므로, 바로 놓아도 Finder 가 받습니다. (처음엔 "약속 파일" 방식이었는데, Finder 가 받을 준비를 하기 전에 놓으면 취소됐습니다.)

## 설치

먼저 Xcode Command Line Tools 가 없으면 설치합니다: `xcode-select --install`

```bash
git clone https://github.com/bkw1769/mac-input-lite.git
cd mac-input-lite
./install.sh                # 둘 다
./install.sh keyswap        # 하나만
```

- 소스에서 빌드해 `~/Library/Application Support/{KeySwap,GestureBtn}/` 에 복사하고, `~/Library/LaunchAgents/` 에 등록합니다.
- 코드 서명은 기본이 ad-hoc 입니다. 개발자 인증서가 있으면 `make SIGN="Apple Development: …"` 로 먼저 빌드하세요. 그러면 다시 빌드해도 macOS 권한이 유지됩니다.
- **gesturebtn 은 처음 실행할 때 권한 2개가 필요합니다.** 시스템 설정 → 개인정보 보호 및 보안 에서 아래 두 항목에 `gesturebtn` 을 켜 주세요. 켜면 15초 안에 자동으로 다시 시작됩니다.
  - **입력 모니터링**
  - **손쉬운 사용**

## 관리

```bash
./keyswap/keyswapctl status | on | off | uninstall
./gesturebtn/gesturebtnctl status | log | on | off | swap | circlezip | uninstall
./uninstall.sh              # 둘 다 제거
```

로그: `~/Library/Logs/GestureBtn.log`

## Karabiner·Options+ 에서 옮겨 올 때

1. 이 도구를 설치하고 동작을 확인합니다.
2. **Karabiner-Elements**: 설정 → Misc → *Uninstall Karabiner-Elements* 로 지웁니다(관리자 암호 필요). 드라이버(시스템 확장)까지 정리되므로 **꼭 재부팅**하세요. 재부팅하지 않으면 남은 데몬 때문에 입력 장치가 사라지는 일이 있었습니다.
3. **Logi Options+**: 앱 설정에서 제거합니다(관리자 암호 필요).

## 알게 된 것

- **Logi Options+ 2.9 와 MX Keys(Bluetooth) 를 같이 쓰면 타이핑 중에 글자가 빠졌습니다**(한글 자음 키가 자주 누락). Options+ 에이전트를 멈추자 누락이 사라졌습니다. Karabiner 가 키보드를 붙잡고 있을 때는 드러나지 않았습니다.
- Karabiner 의 키 처리 흐름: 장치를 `kIOHIDOptionsTypeSeizeDevice` 로 독점한 뒤 가상 HID 키보드(DriverKit)로 다시 보냅니다. 단순 변환만 쓴다면 macOS 기본 `UserKeyMapping` 으로 충분합니다.
- `tools/hidpp-probe.c`: 연결된 Logitech 장치의 버튼(CID) 목록을 확인하는 진단 도구입니다(입력 모니터링 권한 필요).
