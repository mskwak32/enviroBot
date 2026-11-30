# EnviroBot 진행 현황

최종 갱신: 2026-11-20

## 1. 현재 상태

- 단계: Phase 3.3 시작 전(3.1·3.2 완료). `dtparam=i2c_arm=on`으로 i2c-1(RP1, `Synopsys DesignWare I2C adapter`)을 켰고, CJMCU-1080을 3.3 V로 배선해 0x40에서 제조사 ID `0x4954`·장치 ID `0x5010`(SMBus word, 바이트 뒤집힘)을 읽었고, `i2ctransfer`로 측정 1회 `0x68 0xac 0x9e 0x38` → 27.46 ℃, 61.80 %RH로 손 변환했습니다(사용자 제공 2026-11-23, 기준 계측 없음). overlay `envirobot-hdc1080`으로 `1-0040` 장치를 만들었고, 기존 hdc100x 자동 바인딩을 blacklist로 막아 장치만 남은 상태를 확인했습니다. 직접 작성한 i2c_driver `kernel/phase3/hdc1080/hdc1080.c`를 insmod해 probe·bind·`/dev/envirobot_hdc1080` 생성, 측정(26.1~26.3 ℃, 58.1 %RH), rmmod 후 정리를 확인했습니다(사용자 제공 2026-11-23). platform 실습 `kernel/phase3/button/`은 overlay로 생긴 platform 장치 `envirobot-button`과의 매칭·probe(속성·GPIO17 읽기)·remove를 확인했고, `gpioinfo`·`gpioget`으로 GPIO17 점유(`consumer="button"`, 사용자 요청 거부)와 rmmod 후 devm 반납을 확인했습니다(사용자 제공 2026-11-24). Phase 3.1 완료. 3.2: 택트 스위치를 GPIO17–GND에 배선해 `gpioget`으로 누름 Low/뗌 High를, `gpiomon`으로 채터링(최대 1.56 ms, 대부분 뗄 때)을 실측했습니다(사용자 제공 2026-11-24). 3.2 버튼 드라이버(IRQ 양쪽 에지 → 20 ms delayed work → 레벨 확인 → kfifo → misc `/dev/envirobot_button`의 블로킹 read/poll)를 보드에서 시험해 IRQ 184 등록, pull `pd`→`pu`·액티브 로우 적용, `EINVAL`·`EAGAIN`, 3번 누름에 이벤트 6개, rmmod 뒤 IRQ·노드·GPIO 반납을 확인했습니다(사용자 제공 2026-11-26). probe가 pull 전환 직후 레벨을 읽어 부팅 후 첫 insmod에서 `level=1`이 되던 문제는 `msleep(debounce_ms)`로 고쳐 재부팅 후 `level=0`을 확인했고, 인터럽트 9번이 이벤트 6개로 합쳐지는 debounce 동작을 확인했습니다(사용자 제공 2026-11-26). Phase 3.2 완료. 3.3: PCA9685 모듈의 VCC·V+ 분리, 나사 단자 GND, SDA·SCL pull-up(VCC 쪽 약 10 kΩ)을 무전원으로, 서보 전원(충전기 USB-A) 극성과 V+ 약 5 V를 측정했고, A0 패드 납땜 후 Pi 3.3 V·SDA·SCL·GND에 연결해 `i2cdetect`에서 `40`(HDC1080)·`41`·`70`(All-Call), MODE1 `0x11`(기본값)을 확인했습니다(사용자 제공 2026-11-26). overlay `envirobot-servo`(PCA9685 노드만)로 커널 기본 `pwm-pca9685`를 0x41에 바인딩해 `i2cdetect` `UU`·0x70 사라짐, `1-0041/driver` → `pca9685-pwm`, `pwmchip1`(`npwm` 17), dmesg 오류 없음을 확인했습니다(사용자 제공 2026-11-28). sysfs로 채널 0을 20 ms·1.5 ms로 켜고 출력 0을 GPIO27에 연결해 `gpiomon`으로 재니 주기 18.035 ms·High 1.3515 ms(비율은 307/4096과 일치)로, PCA9685 내부 클럭이 약 27.7 MHz로 빠른 것으로 보입니다(사용자 제공 로그 2026-11-30, 계산 직접). 채널 1에 다른 주기(10 ms)를 쓰고 High 1 ms를 쓰자 `EINVAL`(부적절한 인수)이 났고, 그 뒤 채널 0은 주기 17.975 ms·비율 0.07493으로 유지되었습니다(클럭 0.33 % 변동). 멀티미터 평균 247 mV(기대 0.247 V), unexport 후 0 V(사용자 제공 2026-11-30). 서보는 아직 연결하지 않았습니다. 학습 기록 `docs/learning/3-1-1-…`, `3-1-2-…`, `3-3-1-…`, `3-3-2-…`.
- 다음 작업: **Phase 3.3 — PCA9685 클럭 오차(약 +11 %) 보정 방식을 정하고, 서보 한 개를 무부하로 연결하는 3단계(중립점·펄스 범위·방향) 절차와 안전 조건을 정합니다.**
- 미해결: SD 이미지 복원 미시험. PCA9685 실제 주기가 설정의 약 90 %(내부 클럭 약 27.7 MHz 추정), 보정 방식 미정. 커널 6.18.50→6.18.60 변경 후 HDC1080·버튼 모듈 재빌드·로드 미확인(헤더 링크는 6.18.60과 일치).
- 결정: Phase 1~3은 Pi에서 직접 빌드합니다. 커널 실습 소스는 저장소 `kernel/` 아래에서 관리하고 `scripts/sync-to-pi.ps1`로 Pi의 `~/Projects/EnviroBot/kernel/`에 같은 구조로 복사해 빌드합니다. 버튼은 GPIO17(물리 핀 11)과 GND(물리 핀 9) 사이에 택트 스위치를 두고, RP1 내부 pull-up을 써서 누르면 Low가 되는 액티브 로우로 다룹니다(사용자 결정 2026-11-24). 버튼 이벤트는 input 서브시스템 대신 misc 장치 `/dev/envirobot_button`의 블로킹 `read()`·`poll()`로 전달하며, `read()` 한 번이 이벤트 하나(16바이트 `struct envirobot_button_event`: 누름/뗌, `CLOCK_BOOTTIME` ns)입니다(사용자 결정 2026-11-24, Phase 5 HAL 경로와 일관). HDC1080 드라이버의 사용자 입구는 misc 문자 장치 `/dev/envirobot_hdc1080`이며 `read()` 한 번이 측정 한 번(16바이트 `struct hdc1080_sample`: 밀리 ℃, 밀리 %RH, `CLOCK_BOOTTIME` ns)입니다(사용자 결정 2026-11-23). PCA9685는 HDC1080(0x40 고정)과 같은 i2c-1에 두고 A0 패드를 납땜해 0x41로 씁니다(사용자 결정 2026-11-26). 서보 경로는 커널 기본 `pwm-pca9685`가 칩을 소유(PWM 제공자)하고, 직접 작성하는 서보 드라이버가 DT `pwms` 참조로 두 채널을 받아 각도·속도 제한을 적용하며 misc 장치로 제공하는 구조(A안)로 합니다. sysfs `/sys/class/pwm`은 시험 도구로만 씁니다(사용자 결정 2026-11-28). 최종 AOSP 커널에서의 사용 여부는 Phase 4.2에서 대상 커널 확인 후 재검토합니다. HDC1080은 표준 `compatible = "ti,hdc1080"`을 쓰고, 기존 `hdc100x` 자동 로드는 `/etc/modprobe.d/` blacklist로 막습니다(사용자 결정 2026-11-23, AOSP에서는 `CONFIG_HDC100X` 제외로 반영). AOSP 빌드는 Phase 4.1에서 WSL을 구성하고 배포판 가상 디스크를 E:에 둡니다. Ubuntu 직접 설치는 WSL로 막힐 때 재검토합니다.
- 참고: 로드맵 요약은 Notion(Study note / EnviroBot / 프로젝트 개요와 단계별 로드맵)에 있습니다.

## 2. 환경·부품 기준선

| 항목 | 상태 | 근거·실제 값 |
| --- | --- | --- |
| 개발 PC | Windows 11, WSL 미설치 | 직접 확인: Ryzen 7 9800X3D(논리 16), RAM 약 31GB, 여유 공간 C 580GB·D 662GB, OpenSSH 클라이언트. AOSP 빌드용 NVMe(Samsung 970 EVO 500GB)를 E:(NTFS)로 포맷(사용자 제공) |
| 보드 | Raspberry Pi 5 8GB, SSH 접속 확인 | 사용자 제공: 호스트 `raspberrypi`, 사용자 `msk`, 192.168.0.100, aarch64, 메모리 7.9Gi |
| Pi OS SD | 학습용 32GB, 부팅 확인 | 직접 확인(SSH, 2026-10-29): Raspberry Pi OS (Debian 13 trixie), 커널 `6.18.50+rpt-rpi-2712`, 헤더 1:6.18.50-1+rpt1(커널과 일치), gcc 14.2.0(커널 빌드 컴파일러와 같은 버전), GNU Make 4.4.1, `CONFIG_MODULES=y`·`CONFIG_MODULE_UNLOAD=y`. 사용자 제공(2026-11-20): `i2c_arm` 꺼짐(config.txt 6행 주석), `/dev/i2c-13`·`/dev/i2c-14`만 존재(이름 `107d508200.i2c`·`107d508280.i2c`, SoC 내부 HDMI DDC용으로 추정), `CONFIG_HDC100X=m`(기존 `hdc100x.ko` 있음, 미로드). 사용자 제공(2026-11-28): 커널이 `6.18.60+rpt-rpi-2712`로 바뀜(`modinfo` vermagic), `CONFIG_PWM_PCA9685=m`, overlay `i2c-pwm-pca9685a.dtbo` 있음, `/sys/class/pwm`에 `pwmchip0`(RP1 `1f0009c000.pwm`, 4채널), `/lib/modules/6.18.60+rpt-rpi-2712/build` → `linux-headers-6.18.60+rpt-rpi-2712`. 백업: Win32 Disk Imager로 PC에 이미지 백업 완료(사용자 제공 2026-11-20), 복구는 Raspberry Pi Imager 사용자 정의 이미지(미시험) |
| AOSP SD | 최종 통합용 128GB, 분리 보관 | 사용자 제공 |
| 센서 | 온도·습도 (기압 제외) | 사용자 제공: CJMCU-1080 모듈(HDC1080), 칩 사양 2.7~5.5 V·I2C·±0.2 ℃·±2 %RH. 판매 사진 기준 핀 VCC/SDA/SCL/GND, 저항 2개(하나는 `103`=10 kΩ, pull-up 추정)·커패시터, 레귤레이터 없음 → VCC는 Pi 3.3 V. 헤더 납땜 완료(사용자 제공) |
| 화면 | 5인치 터치스크린 | 판매 페이지 직접 확인: 5인치 IPS 800×480, HDMI, 정전식 터치. 사용자 제공: 화면측 mini HDMI + USB(터치·전원 추정). micro HDMI 어댑터 보유(사용자 제공). 무게 미확인 |
| 서보/제어기 | MG946R × 2 / PCA9685 | 사용자 제공: TowerPro 호환 MG946R 2개, PCA9685 모듈 VLT-MD032 1개. 모듈 사진(사용자 제공 2026-11-26): 양 끝 헤더 V+/VCC/SDA/SCL/OE/GND, 뒷면 표기 `VCC 3-5V`·`V+ 6V Max`·`Freq 40-1000Hz`·나사 단자만 역극성 보호(옆 헤더 V+는 보호 없음), 주소 패드 6개(Open=0/Closed=1, 10 kΩ), 출력 220 Ω, 대용량 전해 커패시터, VCC 전원 LED. 기본 주소 0x40이 HDC1080과 겹침. 무전원 측정(사용자 제공 2026-11-26): 나사 단자 한쪽만 헤더 GND와 도통, VCC↔V+ 비도통, SDA·SCL↔VCC 약 10 kΩ(pull-up이 VCC에 연결). 서보 판매 사양: 4.8–7.2 V, 55 g, stall torque 12 kg·cm, 0.20 s/60°(4.8 V), 전류 표기 없음. 채널·실측 범위 미확인 |
| 전원 | Pi/서보 분리, 공통 GND | Pi: 정품 5V 5A 어댑터(사용자 제공). 서보 후보: Toocki TCT67-22KR02(사용자 제공 표기) USB-C1/C2 5V/3A~20V/3.35A, USB-A 3.4-5.5V/5A·5V/3A~20V/3A, C2+A 동시 5V/4.8A. 서보 전원은 이 충전기의 협상 없는 USB-A 5 V(최대 3 A로 가정)를 씁니다(사용자 결정 2026-11-26). 연결 부품: USB2.0 AM to 5P 터미널 케이블 1 m(Coms HB968, 사용자 제공), 단자 표기 `S + D- D+ -`, 피복 표기 `AWM`·`30V`(굵기 표기 없음). 충전기 USB-A 연결 시 케이블 `+`·`-` 사이 약 5 V, 나사 단자 연결 후 헤더 V+–GND 약 5 V·POWER LED 꺼짐(V+와 VCC 분리)(사용자 제공 2026-11-26). 멀티미터 보유(사용자 제공). 실제 전류·전압 저하 미관찰 |
| 기구/버튼 | Pitch/Yaw 지지, GPIO 입력 | 사용자 제공: 택트 스위치, SFB-014 브래킷, 스러스트 볼 베어링 51108. 버튼 핀: GPIO17(물리 11)–GND(물리 9), 내부 pull-up. 배선과 누름 Low/뗌 High 확인(사용자 제공 2026-11-24). 기구 치수 미확인 |

## 3. 체크리스트

근거를 확인한 항목만 체크하고, 근거(출처·날짜, 확인 내용, 학습 기록 위치)를 항목 아래 하위 목록으로 붙입니다. 실패는 완료로 표시하지 않습니다. 재검증에서 실패하면 체크를 다시 열고 현재 실패 상태를 적습니다.

### 시작 전 준비 — 환경과 부품 기준선

- [ ] 개발 PC/Linux 환경·빌드 공간을 확인했습니다.
- [ ] 보드 정상 부팅과 SSH/복구 접근을 확인했습니다.
- [ ] 두 SD 카드와 이미지 복구 절차를 구분했습니다.
  - 현재: Pi OS 이미지 백업 완료, 복원 미시험
- [ ] 실제 보유 부품과 데이터시트를 목록화했습니다.

### Phase 1 — Linux 커널 기초

#### 1.1 커널 모듈 기초

- [x] 커널/사용자 공간의 차이와 시스템 콜·커널·모듈의 역할을 설명했습니다.
  - 출처: 사용자 설명 2026-11-17
- [x] 커널 revision/설정/헤더/툴체인을 확인했습니다.
  - 출처: 사용자 제공 2026-10-23
  - 기록: `docs/learning/1-Linux-커널-기초.md`
- [x] Hello Kernel Module을 작성·빌드했습니다.
  - 출처: 사용자 제공 2026-10-29
  - 기록: `docs/learning/1-Linux-커널-기초.md`
- [x] 보드에서 로드/언로드와 파라미터를 확인하고 dmesg 로그를 남겼습니다.
  - 출처: 사용자 제공·커널 로그 직접 확인 2026-11-17
  - 기록: `docs/learning/1-Linux-커널-기초.md`

### Phase 2 — Linux 디바이스 드라이버 기초

#### 2.1 Character Device

- [x] 장치 등록과 file_operations, open/read/write를 구현·확인했습니다.
  - 출처: 사용자 제공 2026-11-19
  - 기록: `docs/learning/2-2-read-write와-ioctl.md`
- [x] ioctl, 잘못된 입력, 자원 해제를 확인했습니다.
  - 출처: 사용자 제공 2026-11-19
  - 기록: `docs/learning/2-2-read-write와-ioctl.md`
- [x] 사용자 프로그램과 VFS→드라이버 호출 흐름을 설명했습니다.
  - 출처: 사용자 답변 2026-11-20(빈칸 형식)
  - 기록: `docs/learning/2-1-장치-노드와-드라이버-등록.md`
- [x] sysfs·디바이스 모델(device/driver/bus)·장치 노드의 차이를 설명하고 속성을 확인했습니다.
  - 출처: 사용자 답변·보드 결과 2026-11-20
  - 기록: `docs/learning/2-3-sysfs와-디바이스-모델.md`

### Phase 3 — Raspberry Pi 하드웨어 제어

#### 3.1 I2C 환경 센서와 Device Tree

- [x] 온도·습도 센서(HDC1080)의 실제 부품·전기 조건·변환식을 확인했습니다.
  - 출처: 사용자 제공 2026-11-23
  - 내용: ID 0x5449/0x1050, 측정 1회 손 변환
  - 기록: `docs/learning/3-1-1-I2C-버스와-HDC1080.md`
- [x] DT 매칭, probe/remove와 I2C 통신을 확인했습니다.
  - 출처: 사용자 제공 2026-11-23
  - 내용: overlay `ti,hdc1080` → `envirobot-hdc1080` bind, ID·측정 통신, rmmod 후 정리
  - 기록: `docs/learning/3-1-3-HDC1080-i2c-driver.md`
- [x] 온도·습도의 단위/유효성/오차 한계를 기록했습니다.
  - 내용: 밀리 ℃·밀리 %RH, 통신 실패는 errno로 전달, 데이터시트 ±0.2 ℃·±2 %RH, 기준 계측 없음
  - 기록: `docs/learning/3-1-1-I2C-버스와-HDC1080.md`, `docs/learning/3-1-3-HDC1080-i2c-driver.md`
- [x] 실제 장애 또는 복구 가능한 매칭 실패의 원인·재검증을 기록했습니다.
  - 출처: 사용자 제공 2026-11-23
  - 내용: 기존 hdc100x 자동 바인딩 → blacklist 후 lsmod 없음·driver 링크 없음·장치 유지
  - 기록: `docs/learning/3-1-2-Device-Tree와-드라이버-매칭.md` 문제와 해결
- [x] Platform Driver의 작은 실습과 I2C Driver 매칭 경로의 차이를 확인했습니다.
  - 출처: 사용자 제공 2026-11-24
  - 내용: 루트 노드 → platform 장치 `envirobot-button` 매칭·probe(속성, GPIO17 읽기)·remove, GPIO 점유와 devm 반납
  - 기록: `docs/learning/3-1-4-Platform-Driver.md`

#### 3.2 GPIO 버튼과 IRQ

- [x] 실제 입력 회로/핀/DT를 확인했습니다.
  - 출처: 사용자 제공 2026-11-24, 2026-11-26
  - 내용: GPIO17–GND 택트 스위치, overlay 플래그 17 적용 후 `pinctrl` `pd`→`pu`, `gpioinfo` `active-low bias=pull-up`
  - 기록: `docs/learning/3-2-1-GPIO-버튼-입력과-채터링.md`, `3-2-2-버튼-IRQ와-이벤트-전달.md`
- [x] IRQ와 debounce, 이벤트 전달 및 자원 해제를 확인했습니다.
  - 출처: 사용자 제공 2026-11-26
  - 내용: IRQ 184 등록, 인터럽트 9번 → 이벤트 6개(누름·뗌 교대), `EINVAL`·`EAGAIN`, rmmod 뒤 IRQ·`/dev` 노드·GPIO 반납, 재부팅 후 첫 insmod `level=0`
  - 기록: `docs/learning/3-2-2-버튼-IRQ와-이벤트-전달.md`

#### 3.3 PCA9685와 두 서보

- [x] 분리 전원·공통 GND·극성·논리부/V+ 조건을 확인했습니다.
  - 출처: 사용자 제공 2026-11-26
  - 내용: VCC↔V+ 비도통, 나사 단자 GND↔헤더 GND 도통, 서보 전원 극성과 V+ 약 5 V(V+만 인가 시 POWER LED 꺼짐), VCC는 Pi 3.3 V, Pi GND↔모듈 GND 연결, A0 납땜 후 `i2cdetect` `40`·`41`·`70`, MODE1 `0x11`. Pi와 서보 전원을 동시에 연결한 상태는 서보 시험에서 관찰
  - 기록: `docs/learning/3-3-1-PCA9685-전원과-I2C-주소.md`
- [ ] 서보 한 개씩 중립점과 펄스·방향을 확인했습니다.
- [ ] 두 채널과 각도/속도/빈도 제한을 기록했습니다.
- [ ] 두 서보 구동과 전원 안정성을 관찰했습니다.

#### 3.4 V0 기구와 부하 확인

- [ ] 화면·브래킷·혼·베어링을 실측하고 하중 지지를 확인했습니다.
- [ ] 고정 베이스·센서 위치·케이블 간섭을 확인했습니다.
- [ ] 실제 부하에서 Pitch/Yaw 허용 범위와 개선점을 기록했습니다.

### Phase 4 — AOSP 개발 환경

#### 4.1 AOSP 포트 선정과 빌드·부팅

- [ ] 후보별 RPi5 지원·소스·커널·빌드/복구 경로를 비교했습니다.
- [ ] 포트/manifest/커널/툴체인/target 선택 근거를 기록했습니다.
- [ ] 별도 AOSP SD로 직접 빌드한 이미지를 부팅했습니다.
- [ ] ADB·화면·터치와 부팅 로그를 확인했습니다.

#### 4.2 AOSP 대상 커널로 드라이버 이식

- [ ] 드라이버/DT/설정을 대상 커널에 맞춰 재빌드했습니다.
- [ ] 이미지 반영·장치 생성·로딩 방식이 재현됩니다.
- [ ] AOSP에서 센서·IRQ·PCA9685/서보를 확인했습니다.

### Phase 5 — Android 플랫폼 구현

#### 5.1 AIDL HAL

- [ ] 필요한 Native C++ 기초와 작은 네이티브 프로그램의 빌드·실행을 확인했습니다.
- [ ] Binder IPC와 AIDL 계약·네이티브 구현의 역할을 설명했습니다.
- [ ] 단위·유효성·이벤트·두 축·오류 계약을 정의했습니다.
- [ ] 시험 클라이언트→Binder→HAL→커널을 확인했습니다.
- [ ] 장치 오류와 잘못된 명령의 반환을 확인했습니다.

#### 5.2 init / VINTF / SELinux

- [ ] init 기동과 VINTF 선언·빌드 포함을 확인했습니다.
- [ ] 라벨·최소 정책·denial 분석 근거를 남겼습니다.
- [ ] 재부팅 후 enforcing에서 자동 시작·호출됩니다.

#### 5.3 SystemService

- [ ] SystemServer 등록·생명주기·HAL 연결을 확인했습니다.
- [ ] 권한·입력 검증·연결 복구와 관찰 정보를 확인했습니다.

#### 5.4 Framework API

- [ ] Manager/API 등록·가시성·권한을 확인했습니다.
- [ ] 앱에서 정상·권한 거부·장치 오류 전달을 확인했습니다.

### Phase 6 — Android 앱과 로봇 완성

#### 6.1 앱과 캐릭터 상태 머신

- [ ] 8개 상태, 임계값·우선순위·복귀·오류 정책을 정의했습니다.
- [ ] 경계값·히스테리시스·동작 제한을 주입 입력으로 확인했습니다.
- [ ] 터치·대기 애니메이션·아침·HOT·야간 시나리오를 구현했습니다.
- [ ] 실제 센서/터치/기구 연동을 별도로 확인했습니다.

#### 6.2 통합·재현·포트폴리오 정리

- [ ] 부팅 후 전체 시작과 enforcing 동작을 확인했습니다.
- [ ] 센서·버튼·터치에서 화면/서보까지 핵심 시나리오를 재현했습니다.
- [ ] 부하·기간을 명시한 안정성 및 복구 결과를 기록했습니다.
- [ ] 재현 정보·사진/데모·선택 이유·실제 장애·면접 답변을 정리했습니다.

## 4. 미결정 사항

| ID | 항목 | 현재 상태 | 해소할 시점 |
| --- | --- | --- | --- |
| D-001 | 보유 부품 목록·SD 백업/복구 절차 | 부분 확인(2026-11-20): 구매 목록, 화면·충전기 사양, 센서 모듈 핀, Pi 전원. SD 이미지 백업 완료(사용자 제공). 서보 전원 연결(USB-A 터미널 케이블 → 나사 단자) 확인(2026-11-26). 남은 것: MG946R 전류 사양 | Phase 3 전(서보 전원은 3.3 전) |
| D-002 | 센서 모델/조합 | 결정(2026-11-20, 사용자): HDC1080으로 온도·습도만 측정, 기압은 변화가 작아 범위에서 제외. 반영: AGENTS 고정 제약, PROJECT_GUIDE 범위·화면, PLAN 3.1·5.1, 체크리스트 3.1 | 해소 |
| D-003 | 전원 정격·PCA9685 연결·실측 제한 | 부분 결정(2026-11-26): 서보 전원은 충전기 USB-A 5 V, PCA9685는 i2c-1의 0x41(A0 납땜), VCC는 Pi 3.3 V. 남은 것: 서보 전류·전압 저하 실측, 채널·펄스 범위·각도 제한 | Phase 3.3 중 |
| D-004 | 지지 구조·허용 각도·센서 위치 | 미검증 | Phase 3.4 |
| D-005 | AOSP 포트·커널 source/revision/config/toolchain | 미결정 | Phase 4.1 |
| D-006 | 최종 커널 ABI·모듈/DT/이미지 포함 방식 | 미결정 | Phase 4.2 |
| D-007 | 상태 임계값·시간·우선순위·복귀 정책 | 미결정 | Phase 6.1 전 |

범위를 바꾸면 날짜, 승인 근거, PLAN·GUIDE·체크리스트 영향을 이 표에 추가합니다.
