# EnviroBot 포트폴리오 / 디버깅 기록 템플릿

## 1. 프로젝트 소개 템플릿

### 문제

AOSP/BSP 개발에서 App만이 아니라 Kernel Driver부터 Framework까지
이어지는 전체 구조를 직접 경험할 필요가 있었습니다.

### 목표

Raspberry Pi 5와 실제 Sensor/Servo를 사용해 다음 경로를 구현합니다.

``` text
Hardware
→ Kernel Driver
→ AIDL HAL
→ SystemService
→ Framework API
→ Android App
```

### 핵심 구현

- Linux I2C/GPIO/PWM Driver
- Device Tree
- AIDL HAL/Binder
- VINTF/init
- SELinux
- SystemServer/SystemService
- Custom Framework API
- Android UI
- 2-axis physical robot

## 2. 기술 선택 이유 템플릿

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

## 3. 디버깅 기록

### Case \#001

**날짜:**

**계층:** Kernel / DT / HAL / Binder / SELinux / Framework / App /
Hardware

**증상:**

``` text
여기에 증상을 기록
```

**예상 원인:**

1.  
2.  
3.  

**확인 명령:**

``` bash
# 실행한 명령
```

**관찰 결과:**

``` text
로그
```

**실제 원인:**

**수정 내용:**

**재검증:**

**배운 점:**

------------------------------------------------------------------------

## 4. 반드시 남길 대표 장애 사례

### Device Tree

- `compatible` mismatch
- `probe()`가 호출되지 않는 상황
- DT와 Driver matching 과정을 설명

### SELinux

- `avc: denied`
- 어떤 subject가 어떤 object에 어떤 permission으로 거부되었는지 분석
- 최소 권한 rule로 해결

### HAL

- service 등록 실패
- init/VINTF/Binder 중 어느 계층의 문제인지 분리

### Hardware

- Servo 전원 문제
- GND 문제
- Cable interference 또는 기구 하중 문제

## 5. 면접 대비 질문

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

## 6. Demo 영상 구성

권장 3~5분:

``` text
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

화려한 영상보다 **전체 Stack을 본인이 직접 연결했다는 사실이 명확하게
보이는 영상**을 목표로 합니다.

## 7. 최종 자기 점검

프로젝트가 끝났을 때 코드 없이 화이트보드에서 다음 그림을 그리고 설명할
수 있어야 합니다.

``` text
App
 ↓
Framework Manager
 ↓
System Service
 ↓ Binder
AIDL HAL
 ↓
Kernel Driver
 ↓
Device Tree
 ↓
I2C / GPIO / PWM
 ↓
Hardware
```

그리고 각 화살표에서 “어떤 인터페이스로 통신하는지”, “문제가 나면 어떤
로그를 보는지”까지 설명할 수 있으면 이 프로젝트의 학습 목표를 달성한
것입니다.
