# EnviroBot 포트폴리오 / 디버깅 기록

면접과 포트폴리오에 쓸 요약입니다. 상세 내용은 연결된 학습 기록(`docs/learning/`)에 둡니다. 실제 구현·로그·선택 근거가 없는 항목은 비워 둡니다.

## 1. 기술 선택 이유

### 왜 Raspberry Pi 5인가?

답변:

### 왜 Android/AOSP인가?

답변:

### 왜 Sensor를 Kernel Driver로 직접 구현했는가?

답변:

### 왜 AIDL HAL을 사용했는가?

답변:

### 왜 App에서 HAL을 직접 호출하지 않았는가?

답변:

### 왜 Servo가 2개뿐인가?

답변:

### 왜 MQTT/Server/AI를 제외했는가?

답변:

## 2. 장애 기록

반드시 남길 대표 사례:

- Device Tree: `compatible` 불일치, `probe()`가 호출되지 않는 상황, DT와 드라이버의 매칭 과정 설명
- SELinux: `avc: denied`에서 subject/object/permission 분석, 최소 권한 규칙으로 해결
- HAL: 서비스 등록 실패를 init/VINTF/Binder 중 어느 계층 문제인지 분리
- Hardware: 서보 전원, GND, 케이블 간섭 또는 기구 하중 문제

| ID | 날짜 | 계층 | 증상 | 원인 | 해결 | 상세 |
| --- | --- | --- | --- | --- | --- | --- |
| F-001 | 2026-11-23 | Kernel / Device Tree | HDC1080 DT 노드를 넣자 우리 드라이버를 올리기 전에 0x40이 `UU`, `driver` 링크가 `hdc100x` | 장치 MODALIAS `of:…Cti,hdc1080`이 커널 기본 모듈 hdc100x의 alias와 일치해 udev가 자동 로드·바인딩 | 표준 바인딩은 유지하고 `/etc/modprobe.d/` blacklist로 자동 로드만 차단. 재부팅 후 장치만 남고 드라이버 없음, `i2cdetect` `40` 확인 | [3-1-2 학습 기록](learning/3-1-2-Device-Tree와-드라이버-매칭.md#기존-hdc100x-드라이버가-hdc1080을-먼저-차지함) |
| F-002 | 2026-11-26 | Kernel / GPIO | 부팅 후 첫 insmod에서만 버튼을 뗀 상태가 누름(`level=1`)으로 읽혀 첫 누름 이벤트가 빠질 상황 | DT의 pull-up 플래그로 pull이 `pd`→`pu`로 바뀐 직후 probe가 레벨을 읽어, 전압이 오르기 전 Low 값을 기준 상태로 삼음 | probe에서 레벨을 읽기 전 `msleep(debounce_ms)`. 재부팅 후 `level=0` 재현 확인 | [3-2-2 학습 기록](learning/3-2-2-버튼-IRQ와-이벤트-전달.md#문제-부팅-후-첫-insmod에서-뗀-상태가-누름으로-읽혔다) |

## 3. 면접 대비 질문

- Linux Kernel Driver에서 `probe()`는 언제 호출되는가?
- Device Tree의 `compatible`은 어떤 역할을 하는가?
- Character Device와 sysfs의 차이는?
- `ioctl()`은 왜 사용하는가?
- User Space와 Kernel Space 사이 데이터 복사는 어떻게 하는가?
- I2C Driver는 Device와 어떻게 match되는가?
- IRQ handler에서 하면 안 되는 작업은 무엇인가?
- Binder는 왜 필요한가?
- HAL은 Framework와 Kernel 사이에서 어떤 역할을 하는가?
- AIDL HAL과 Framework AIDL의 차이는?
- VINTF는 왜 필요한가?
- Android init `.rc`의 역할은?
- SELinux domain/type은 무엇인가?
- `avc: denied`를 어떻게 분석했는가?
- SystemServer와 SystemService의 관계는?
- App이 Hardware에 직접 접근하지 않게 한 이유는?
- Android boot 과정에서 Zygote와 SystemServer는 언제 시작되는가?
- Driver가 정상인데 App에서 값이 안 보인다면 어디부터 확인할 것인가?

## 4. 데모 영상 구성

권장 3~5분. 화려함보다 전체 스택을 직접 연결했다는 사실이 드러나도록 구성합니다.

```text
00:00 완성된 EnviroBot
00:15 프로젝트 목적
00:40 Architecture
01:10 Sensor → UI Demo
01:40 Button IRQ → Reaction Demo
02:10 Framework API 코드
02:30 HAL/Binder
02:50 Kernel Driver + Device Tree
03:20 SELinux/Debug 사례
03:50 전체 결과 및 배운 점
```
