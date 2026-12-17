# Auto Keyboard Writer (ESP32-S3-ePaper-1.54 + CH9329)

**Waveshare ESP32-S3-ePaper-1.54** 보드와 **CH9329 UART-to-USB HID** 모듈을 조합한 하드웨어 자동 타이핑 장치입니다.
GitHub Pages 웹 페이지에서 **Web Bluetooth(BLE)** 로 전문(최대 64KB, 한글/영문/코드)을 전송한 뒤, 보드 측면의 물리 버튼으로 즉시 주입을 시작하거나 중지할 수 있습니다.

## 주요 기능

- **다중 전문 영구 저장 (최대 16개 · 내장 플래시 LittleFS)**: ESP32-S3 내부 플래시에 제목·전문·타이핑 설정을 최대 16개까지 영구 저장합니다. 전원을 껐다 켜도 그대로 유지되며, 미리 저장해 두면 폰/PC 없이 단독으로 골라서 입력할 수 있습니다.
- **GitHub Pages Web Bluetooth 전송 (`docs/`)**: 별도 앱 설치 없이 Chrome/Edge(PC·Android)에서 BLE 연결 후 새 슬롯 추가·덮어쓰기·선택·삭제 가능 (128B 청크 + IEEE CRC32 무결성 검증)
- **물리 버튼 직관 제어**:
  - **대기 중 ▲ 위 버튼** (기본 `BOOT / GPIO0`): 현재 선택된 전문 **주입 시작**
  - **대기 중 ▼ 아래 버튼** (기본 `PWR / GPIO18`): 저장된 **다음 전문으로 전환** (`[1/N] → [2/N] → ...`)
  - **주입 중 ▼ 아래 버튼**: 하드웨어 인터럽트로 **즉시 주입 중지** + 모든 키 해제(All-Keys-Up)
  - 웹 UI의 **[위/아래 버튼 반전]** 버튼으로 보드를 쥔 방향에 맞게 즉시 스왑 가능 (NVS 영구 저장)
  - 대기 상태에서 `PWR` 버튼을 **3.5초 길게 누르면** 리튬 배터리 전원 안전 종료
- **한글(두벌식) + 영문 자동 전환**: UTF-8 한글 완성형(`가`~`힣`) 및 자모(`ㄱ`~`ㅣ`)를 두벌식 키 입력으로 자동 분해하고, 대상 OS에 맞는 한/영 전환 키(Right Alt, 한/영 0x90, Shift+Space, Ctrl+Space, Caps Lock)를 자동 삽입
- **1.54" e-Paper 상태 표시**: BLE/CH9329 상태, 배터리 잔량, 현재 슬롯 번호·제목(`[2/5] Title`), 글자 수, 주입 진행률, 동적 버튼 안내(`START` / `NEXT` / `STOP`) 표시

---

## 하드웨어 배선 (Waveshare ESP32-S3-ePaper-1.54 ↔ CH9329)

Waveshare ESP32-S3-ePaper-1.54의 **2×6PIN (2.54mm) 확장 헤더**와 CH9329 모듈을 아래처럼 연결합니다.

| Waveshare ESP32-S3-ePaper-1.54 (확장 헤더) | CH9329 모듈 | 비고 |
|---|---|---|
| **TXD (`GPIO43`)** | **RXD** | 필수 (키 입력 패킷 전송, 9600 bps 8N1) |
| **RXD (`GPIO44`)** | **TXD** | 권장 (CH9329 응답/USB 연결 상태 확인용) |
| **GND** | **GND** | 필수 (공통 접지) |
| **5V / VSYS** | **연결 금지 (NC)** | ⚠️ 아래 주의사항 필독 |

> **⚠️ 전원 연결 주의사항**
> CH9329 모듈은 대상 PC의 USB 포트에 꽂히면 PC로부터 5V 전원을 공급받습니다.
> ESP32-S3 보드가 USB-C 또는 리튬 배터리로 별도 구동 중인 상태에서 CH9329의 `VCC(5V)` 핀을 ESP32의 `5V/VSYS`와 연결하면 **두 전원이 충돌(역류)**하여 보드나 PC USB 포트가 손상될 수 있습니다. 반드시 **`TX`, `RX`, `GND` 3선만 연결**하세요.

### CH9329 점퍼 설정
- 공장 출하 기본값인 **Mode 0 (표준 USB 키보드+마우스 HID, 9600 bps)** 을 그대로 사용합니다. (`MODE0/1`, `CFG0/1` 점퍼를 모두 오픈 상태로 유지)

---

## 펌웨어 설치 및 다운로드 (`firmware/`)

### 방법 A: 웹사이트에서 원클릭 설치 또는 `.bin` 다운로드 (추천)
GitHub Pages(`https://<username>.github.io/Auto-keyboard-writer/`) 하단의 **[펌웨어 설치 & 다운로드]** 섹션에서 GitHub Actions가 자동 빌드한 최신 바이너리를 바로 받을 수 있습니다.

1. 보드 버전을 선택합니다. (`V2`: 8MB Flash / 8MB PSRAM, `V1`: 4MB Flash / 2MB PSRAM)
2. **USB-C로 웹에서 바로 설치** 버튼을 클릭해 별도 도구 없이 Chrome/Edge에서 즉시 플래싱하거나,
   **통합 펌웨어(`.bin`)** 파일을 내려받아 `esptool` / Espressif Flash Download Tool로 `0x0` 주소에 직접 기록합니다.

### 방법 B: PlatformIO로 직접 빌드 및 업로드
[PlatformIO (VS Code 확장)](https://platformio.org/) 환경을 사용합니다.
보드 뒷면 또는 PCB 좌상단에 **`V2` 표기**가 있는지 먼저 확인하세요.

- **V2 보드 (기본, 8MB Flash / 8MB PSRAM, ESP32-S3-PICO-1-N8R8)**:
  ```bash
  cd firmware
  pio run -e waveshare_epaper_v2 -t upload
  ```
- **V1 보드 (구형, 4MB Flash / 2MB PSRAM, ESP32-S3FH4R2)**:
  ```bash
  cd firmware
  pio run -e waveshare_epaper_v1 -t upload
  ```

> 빌드 완료 시 `firmware/scripts/merge_bin.py`가 자동으로 `0x0` 플래싱용 통합 바이너리(`.pio/build/<env>/firmware-merged.bin`)를 생성합니다.
> USB 포트가 잡히지 않을 때는 **BOOT 버튼을 누른 상태에서 USB-C 케이블을 연결**하면 다운로드 모드로 진입합니다.

---

## GitHub Pages 활성화

저장소에 이미 `.github/workflows/pages.yml` 이 포함되어 있습니다.

1. GitHub 저장소 **Settings → Pages** 이동
2. **Build and deployment → Source** 를 **GitHub Actions** 로 선택
3. `main` 브랜치에 푸시하면 `https://<username>.github.io/Auto-keyboard-writer/` 에 자동 배포됩니다.

---

## 사용 순서

1. CH9329 모듈의 USB를 키보드를 입력할 **대상 PC**에 연결합니다.
2. ESP32-S3-ePaper-1.54의 전원을 켭니다. (배터리 사용 시 `PWR` 버튼을 길게 눌러 켜기)
3. 스마트폰(Android Chrome) 또는 PC(Chrome/Edge)로 GitHub Pages에 접속해 **[BLE 기기 연결]** → `AutoKB-ePaper` 선택.
4. 전송할 전문을 입력하고(필요 시 한/영 전환 키 및 입력 속도 조정) **[블루투스로 전문 전송]** 클릭.
5. e-Paper 화면이 **`READY`** 로 바뀌면 대상 PC의 입력창에 커서를 둔 뒤:
   - **위 버튼** 클릭 → 자동 키보드 주입 시작
   - **아래 버튼** 클릭 → 즉시 주입 중지 및 모든 키 해제

---

## 단위 테스트

펌웨어의 CH9329 패킷 체크섬·CRC32·한글 두벌식 분해 로직과 웹 앱의 JS 로직 간 비트 단위 일치 여부를 호스트에서 바로 검증할 수 있습니다.

```bash
# C++ 펌웨어 핵심 모듈 테스트
g++ -std=c++17 -Wall -Wextra -Werror -Ifirmware/include \
  firmware/src/ch9329.cpp firmware/src/keymap.cpp tests/test_keymap.cpp \
  -o /tmp/test_keymap && /tmp/test_keymap

# 웹 앱 Hangul / CRC32 테스트
node tests/test_hangul.mjs
```
