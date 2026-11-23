# Phase 3 — Raspberry Pi 하드웨어 제어

## 요약

Phase 3에서는 Pi 밖의 실제 부품을 커널과 연결합니다. 첫 부품은 온도·습도 센서 HDC1080이고, Pi와는 **I2C 버스**로 연결됩니다. 드라이버를 쓰기 전에 먼저 "선이 제대로 이어졌고, 그 끝에 정말 HDC1080이 있다"는 것을 사용자 공간 도구로 확인했습니다.

![I2C 버스의 구조](assets/3-i2c-bus.svg)

| 용어 | 한 줄 정의 | 비유 |
| --- | --- | --- |
| I2C | 데이터선 SDA와 클럭선 SCL 두 개를 여러 장치가 공유하는 동기식 직렬 버스 | 한 교실에서 선생님이 번호로 학생을 부르는 방식 |
| SDA | 데이터 비트를 싣는 양방향 신호선. 그 바이트를 보내는 쪽이 비트를, 받는 쪽이 ACK를 싣는다 | — |
| SCL | 마스터가 만드는 클럭 신호선. 펄스 1개가 비트 1개의 전송 구간이고, 주파수가 곧 전송 속도(100 kHz, 400 kHz 등) | 합주의 지휘봉 |
| 마스터 / 장치 | 클럭을 만들고 START로 통신을 시작하는 쪽(Pi) / 자기 주소가 불렸을 때만 응답하는 쪽(센서) | 선생님 / 학생 |
| 주소 | 버스 위에서 장치를 구분하는 7비트 번호. HDC1080은 0x40 | 출석 번호 |
| ACK / NACK | 바이트마다 9번째 클럭에서 받는 쪽이 SDA를 Low로 두면 ACK(받았음), High로 두면 NACK | "네" / 무응답 |
| pull-up 저항 | 신호선과 전원(VCC) 사이에 연결된 저항. 어떤 장치도 선을 Low로 끌어내리지 않을 때 선 전압을 VCC(High)로 만든다 | 손을 떼면 다시 올라오는 스프링 |
| 레지스터 | 장치 안에서 번호로 구분되는 작은 저장 칸. 읽고 쓰는 단위 | 사물함 번호 |
| 엔디언 | 여러 바이트를 숫자 하나로 묶을 때 어느 바이트를 큰 자리로 볼지의 규칙 | 날짜를 "연-월-일"로 쓰느냐 "일-월-연"으로 쓰느냐 |

## 배운 내용

### I2C 버스 — 선 두 개와 주소

I2C(Inter-Integrated Circuit)는 Philips(현 NXP)가 만든 2선식 **동기식 직렬 버스** 규격입니다. 낱말을 나눠 보면 다음과 같습니다.

- 직렬(serial): 비트를 선 하나로 한 개씩 차례로 보냅니다. 여러 비트를 여러 선으로 동시에 보내는 병렬(parallel)과 반대입니다.
- 동기식(synchronous): 데이터선과 별도로 **클럭선**을 두고, 송신자와 수신자가 같은 클럭에 맞춰 비트 경계를 정합니다. UART처럼 클럭선 없이 양쪽이 미리 약속한 속도(baud rate)로 비트 경계를 추정하는 방식은 비동기식(asynchronous)이라고 합니다.
- 버스(bus): 여러 장치가 같은 선을 공유합니다.

신호선은 두 개이고, 모든 장치는 GND를 공통으로 연결합니다(전압은 GND 기준으로 측정되므로).

- SDA(Serial Data): **데이터 신호선**입니다. 양방향이어서, 한 바이트를 보내는 쪽이 그 8비트를 싣고 받는 쪽이 9번째 비트(ACK)를 싣습니다. 쓰기에서는 마스터가 데이터를, 읽기에서는 장치가 데이터를 싣습니다.
- SCL(Serial Clock): **클럭 신호선**입니다. 클럭은 Low와 High를 일정한 주기로 반복하는 펄스열이고, 마스터가 만듭니다. 클럭 펄스 1개가 비트 1개의 전송 구간이므로 SCL 주파수가 곧 전송 속도입니다. 규격상 Standard mode는 최대 100 kHz, Fast mode는 최대 400 kHz입니다. HDC1080은 400 kHz까지 지원하고, Pi의 `i2c_arm`은 따로 지정하지 않으면 100 kHz로 동작합니다.

#### 클럭과 데이터의 규칙

![I2C 타이밍: START, 주소 바이트, ACK, STOP](assets/3-i2c-timing.svg)

수신자가 SDA를 언제 읽어야 하는지는 SCL이 정합니다. 규칙은 다음과 같습니다.

1. SDA는 **SCL이 Low인 동안에만** 바뀔 수 있습니다. 송신자는 이 구간에 다음 비트를 SDA에 올려놓습니다.
2. **SCL이 High인 동안** SDA는 고정되어 있어야 하고, 수신자는 이 구간에 SDA 값을 읽습니다(샘플링).
3. 예외로, SCL이 High인 동안 SDA가 바뀌면 그것은 데이터가 아니라 **제어 신호**입니다.
   - START(S): SCL High 상태에서 SDA가 High → Low. 통신 시작
   - STOP(P): SCL High 상태에서 SDA가 Low → High. 통신 끝, 버스 해제
   - Repeated START(Sr): STOP 없이 다시 START. 버스를 다른 마스터에게 넘기지 않고 방향(쓰기→읽기)을 바꿀 때 씁니다.
4. 데이터는 바이트 단위로 보냅니다. 1바이트 = 8비트(최상위 비트 MSB부터) + 9번째 클럭의 ACK/NACK 비트입니다. 그래서 1바이트에 클럭 9개가 필요합니다.

규칙 1·2 덕분에 수신자는 "클럭이 High인 순간의 SDA"만 보면 됩니다. 송신자와 수신자의 내부 시계가 조금 달라도 비트가 어긋나지 않습니다. 클럭선이 없는 비동기식이 양쪽 속도를 정확히 맞춰야 하는 것과 다른 점입니다.

#### 주소 바이트와 ACK

START 직후 마스터가 보내는 첫 바이트는 **주소 바이트**입니다.

```
비트:  7  6  5  4  3  2  1 | 0
      ── 7비트 주소 ──────── | R/W   (0 = 쓰기, 1 = 읽기)

0x40 쓰기:  1 0 0 0 0 0 0 | 0   = 0x80
0x40 읽기:  1 0 0 0 0 0 0 | 1   = 0x81
```

그래서 "주소 0x40"은 버스 위에서 실제로 0x80(쓰기) 또는 0x81(읽기)이라는 바이트로 나타납니다. 데이터시트나 도구가 7비트 주소(0x40)로 쓰는지, R/W를 붙인 8비트 값(0x80/0x81)으로 쓰는지 헷갈리기 쉬운 부분입니다. 리눅스 도구와 커널은 7비트 주소를 씁니다.

9번째 클럭에서 마스터는 SDA를 놓습니다(구동하지 않음). 이때 버스의 모든 장치가 주소를 비교하고, 일치하는 장치만 SDA를 Low로 끌어내립니다. 마스터는 9번째 클럭의 High 구간에서 SDA를 읽어 다음처럼 판단합니다.

- Low이면 **ACK**(acknowledge): 그 주소의 장치가 있고 응답했다
- High이면 **NACK**(not acknowledge): 아무도 끌어내리지 않아 pull-up 때문에 High로 남았다. 장치가 없거나, 있어도 지금 응답할 수 없다

ACK는 항상 "그 바이트를 받은 쪽"이 보냅니다. 마스터가 장치에서 데이터를 읽을 때는 마스터가 받는 쪽이므로, 바이트마다 마스터가 ACK를 보냅니다. 마지막 바이트에는 NACK을 보내 "이제 그만 보내라"고 알립니다.

`i2cdetect`가 주소별로 장치를 찾아내는 원리가 이 ACK입니다. `START → 주소+W → ACK 확인 → STOP`만 보내고, ACK가 오면 그 주소에 장치가 있다고 표시합니다.

HDC1080의 주소는 0x40으로 고정되어 있습니다. Phase 3.3의 PCA9685도 같은 i2c-1 버스에 붙는데, 주소가 다르므로 함께 쓸 수 있습니다.

#### 선을 Low로만 끌어내리는 이유: open-drain과 pull-up

I2C 장치의 SDA·SCL 출력단은 **open-drain**(바이폴라 트랜지스터라면 open-collector) 구조입니다. 출력 트랜지스터가 신호선과 GND 사이에만 있고, 신호선과 전원 사이에는 출력 소자가 없습니다. 그래서 장치가 할 수 있는 일은 두 가지뿐입니다.

| 장치의 동작 | 트랜지스터 | 선의 상태 |
| --- | --- | --- |
| Low 출력 | 켬 → 선이 GND에 연결됨 | Low(약 0 V) |
| 놓음(release) | 끔 → 선에서 전기적으로 떨어짐(고임피던스) | 다른 장치가 Low로 끌어내리지 않으면 pull-up 저항을 통해 VCC까지 올라가 High |

High를 만드는 것은 장치가 아니라 pull-up 저항입니다. 그 결과 선의 상태는 "**한 장치라도 Low를 출력하면 Low, 모두 놓았을 때만 High**"가 됩니다. 이것을 wired-AND라고 합니다.

이 구조가 필요한 이유는 합선 방지입니다.
- 장치가 선을 VCC에 직접 연결해 High를 출력할 수 있다면(push-pull 출력), 한 장치가 High를, 다른 장치가 Low를 출력하는 순간 VCC와 GND가 두 트랜지스터를 거쳐 바로 이어져 큰 전류가 흐릅니다.
- open-drain에서는 아무리 겹쳐도 "Low가 이긴다"로 끝나고, 흐르는 전류는 pull-up 저항이 제한합니다.

ACK(받는 쪽이 9번째 클럭에 SDA를 Low로 끌어내림)도 이 구조 덕분에 가능합니다. SCL도 open-drain이므로, 장치가 준비되지 않았을 때 SCL을 Low로 붙잡아 마스터를 기다리게 하는 클럭 스트레칭(clock stretching)도 규격에 있습니다. HDC1080은 이 방식 대신, 측정 중에 읽기 요청이 오면 NACK으로 응답합니다.

pull-up 저항값에는 다음과 같은 트레이드오프가 있습니다.
- 너무 크면: 선이 Low에서 High로 올라가는 시간(선의 정전 용량을 저항으로 충전하는 시간)이 길어집니다. 클럭이 빠르면 다음 비트 전에 High에 도달하지 못합니다.
- 너무 작으면: 장치가 Low를 출력할 때 흐르는 전류가 커집니다.

보통 수 kΩ ~ 10 kΩ을 씁니다.

#### 신호 전압은 pull-up이 연결된 전압이다

선이 1일 때의 전압은 pull-up 저항이 연결된 전원의 전압과 같습니다. 그래서 다음 관계가 생깁니다.

```
모듈 VCC ── pull-up 저항 ── SDA/SCL ── Pi GPIO2/GPIO3
   5 V면 →  신호도 5 V  →  3.3 V용 Pi 핀에 무리
 3.3 V면 →  신호도 3.3 V →  안전
```

HDC1080 칩 자체는 2.7~5.5 V에서 동작하므로 5 V를 줘도 센서는 멀쩡합니다. 위험해지는 것은 Pi 쪽입니다. 이것이 "칩 데이터시트만으로는 부족하고 모듈 기판을 봐야 하는" 이유입니다.

#### 실습: CJMCU-1080 모듈의 전원 조건

| 확인한 것 | 관찰 | 해석 |
| --- | --- | --- |
| 핀 | VCC, SDA, SCL, GND 4개 | Pi 물리 핀 1(3.3 V), 3(SDA), 5(SCL), 6(GND)에 연결 |
| 기판 부품 | 칩(631R 표기), 저항 2개(하나는 `103` = 10 × 10³ = 10 kΩ), 커패시터 1개 | 저항은 SDA/SCL pull-up으로 보이고, 커패시터는 전원 노이즈를 흡수하는 디커플링용 |
| 레귤레이터 | 없음 | VCC가 그대로 칩과 pull-up에 전달되므로 VCC는 반드시 3.3 V |

Pi도 GPIO2/3에 자체 pull-up을 갖고 있습니다. 모듈 저항과 병렬이 되어 합성 저항이 조금 작아질 뿐, 동작에는 문제가 없습니다.

### Pi 5의 I2C 버스 — 칩이 둘이다

![Pi 5의 I2C 버스 구성](assets/3-pi5-i2c-buses.svg)

Pi 5에는 프로세서 칩인 BCM2712(SoC, System on Chip: CPU와 주변 장치를 한 칩에 넣은 것)와, 입출력만 맡는 RP1 칩이 따로 있습니다. 40핀 헤더의 GPIO는 RP1에 연결되어 있습니다. I2C 컨트롤러도 양쪽에 있어서, `/dev/i2c-N` 번호만 보고는 어느 칩의 어느 버스인지 알 수 없습니다. 이럴 때 Phase 2에서 배운 sysfs의 `name` 속성으로 확인합니다.

#### I2C를 켜기 전과 후

I2C를 켜기 전에도 `/dev/i2c-13`, `/dev/i2c-14`가 있었습니다. 이름이 `107d508200.i2c`처럼 주소 모양인 것은 SoC 내부 컨트롤러라는 뜻이고, HDMI 단자 두 개에 하나씩 붙어 모니터 정보(EDID)를 읽는 데 쓰이는 것으로 보입니다. 화면 출력에 필요하므로 설정과 무관하게 항상 켜져 있습니다.

40핀 헤더용 버스 i2c-1은 Pi의 Device Tree에 "꺼짐(disabled)"으로 기술되어 있습니다. Device Tree는 "이 보드에 어떤 장치가 어디에 있는가"를 커널에 알려 주는 하드웨어 설명서입니다. `config.txt`의 `dtparam=i2c_arm=on`은 부팅 때 펌웨어가 그 항목을 "켜짐(okay)"으로 바꾸게 하는 스위치입니다. 켜진 항목을 보고 커널이 컨트롤러 드라이버를 매칭하면 버스가 등록되고 `/dev/i2c-1`이 생깁니다.

#### 버스가 생기는 것과 센서에 드라이버가 붙는 것은 다르다

지금 생긴 것은 **버스(컨트롤러)** 입니다. 버스 위의 HDC1080에는 아직 아무 드라이버도 붙어 있지 않고, `i2cget` 같은 도구가 `/dev/i2c-1`을 통해 직접 말을 걸 뿐입니다. 센서에 커널 드라이버를 붙이는 일, 즉 Device Tree에 센서 노드를 적고 `compatible`로 드라이버와 매칭하는 것이 Phase 3.1의 본론입니다.

#### 실습: i2c-1 켜기

`config.txt`를 복사해 둔 뒤 6행의 `#dtparam=i2c_arm=on`에서 `#`을 지우고 재부팅했습니다.

```
$ ls /dev/i2c*
/dev/i2c-1  /dev/i2c-13  /dev/i2c-14
  └ 새로 생김  └──── 켜기 전부터 있던 SoC 쪽 버스

$ cat /sys/bus/i2c/devices/i2c-1/name
Synopsys DesignWare I2C adapter
└ RP1 안의 I2C 컨트롤러 설계(IP) 이름. 칩 회사가 Synopsys의 설계를 사서 넣은 것
```

| 확인한 것 | 관찰 | 해석 |
| --- | --- | --- |
| 켜기 전 | `/dev/i2c-13`, `/dev/i2c-14`만 있음. 이름 `107d508200.i2c`, `107d508280.i2c` | SoC 쪽 버스는 항상 켜져 있고, 헤더 버스는 없음 |
| 켜기 후 | `/dev/i2c-1` 추가, 이름 `Synopsys DesignWare I2C adapter` | `dtparam` 한 줄로 DT 항목이 켜져 RP1의 컨트롤러가 등록됨 |

`name`의 형식이 다른 이유는 컨트롤러 드라이버가 정하기 때문입니다. RP1 쪽 `i2c-designware` 드라이버는 고정된 설명 문자열을 쓰고, SoC 쪽 드라이버는 DT의 장치 이름(주소)을 씁니다.

### 레지스터 읽기와 엔디언

![I2C 레지스터 읽기와 바이트 순서](assets/3-i2c-word-read.svg)

HDC1080 안에는 번호가 붙은 레지스터가 있습니다. 데이터시트 기준으로 다음과 같습니다.

| 레지스터 | 내용 |
| --- | --- |
| 0x00 | 온도 측정값 |
| 0x01 | 습도 측정값 |
| 0x02 | 설정 |
| 0xFE | 제조사 ID, 0x5449 |
| 0xFF | 장치 ID, 0x1050 |

#### 레지스터 하나를 읽는 순서

`i2cget -y 1 0x40 0xfe w`는 버스에서 다음 순서로 동작합니다.

```
S  0x80(0x40+W)  A  0xFE  A  Sr  0x81(0x40+R)  A  0x54  A  0x49  N  P
└───────── 마스터 → 센서 ─────┘    └─ 마스터 → 센서 ─┘  └─ 센서 → 마스터 ─┘
S=START  Sr=Repeated START  P=STOP  A=ACK  N=NACK
```

1. Pi가 START를 보내고 주소 바이트 0x80(0x40 + 쓰기)을 보냅니다. 센서가 ACK합니다.
2. Pi가 레지스터 번호 0xFE를 보냅니다. 센서가 ACK하고, 내부의 레지스터 포인터(다음에 읽을 위치)를 0xFE로 맞춥니다.
3. Pi가 STOP 없이 Repeated START를 보내고 주소 바이트 0x81(0x40 + 읽기)을 보냅니다. 센서가 ACK합니다.
4. 이제 센서가 SDA에 데이터를 싣고, Pi는 계속 클럭만 만듭니다. 첫 바이트 0x54를 받은 Pi가 ACK를 보내고, 둘째 바이트 0x49를 받은 Pi는 NACK을 보내 전송을 끝내게 합니다.
5. Pi가 STOP을 보내 버스를 놓습니다.

1과 3에서 같은 장치를 두 번 부르는 이유가 있습니다. 주소 바이트의 R/W 비트가 그 뒤 데이터의 방향을 정하므로, 방향을 바꾸려면 주소 바이트를 다시 보내야 합니다. 그래서 "어디를 읽을지 알려 주는 쓰기"와 "실제로 받는 읽기"를 나눕니다. STOP 대신 Repeated START를 쓰는 이유도 있습니다. 그 사이에 다른 마스터가 버스를 가져가 포인터를 바꾸는 일을 막기 위해서입니다.

#### 같은 바이트가 뒤집혀 보이는 이유

HDC1080은 큰 자리 바이트(MSB)를 먼저 보냅니다(빅 엔디언). 반면 `i2cget`의 `w` 모드는 SMBus(I2C 위에 만든 규약)의 word 읽기를 쓰는데, SMBus는 먼저 온 바이트를 작은 자리(LSB)로 해석합니다(리틀 엔디언). 그래서 같은 두 바이트가 `0x4954`로 보입니다. 값이 틀린 것이 아니라 묶는 순서가 다를 뿐입니다.

이 차이는 Phase 3.1 드라이버에서 그대로 문제가 됩니다. 커널의 SMBus word 읽기 함수도 리틀 엔디언으로 묶어 주므로, HDC1080 값을 쓰려면 바이트를 뒤집어야 합니다. 온도·습도처럼 숫자로 계산하는 값에서 이를 빠뜨리면 엉뚱한 값이 나옵니다.

#### 실습: 0x40에 정말 HDC1080이 있다

```
$ i2cget -y 1 0x40 0xfe w
0x4954      ← 데이터시트 0x5449를 뒤집은 값. 0x54 0x49 = ASCII 'T' 'I'
$ i2cget -y 1 0x40 0xff w
0x5010      ← 데이터시트 0x1050을 뒤집은 값
```

| 확인한 것 | 관찰 | 해석 |
| --- | --- | --- |
| 제조사 ID | `0x4954` | 주소 0x40의 장치가 ACK했고, TI 제품임 |
| 장치 ID | `0x5010` | HDC1080임. 배선·전원·주소가 모두 맞음 |

주소에 대답했다는 것만으로는 "무언가 있다"까지만 알 수 있습니다. ID 레지스터까지 읽으면 "기대한 바로 그 칩"이라는 것을 확인할 수 있습니다. 드라이버의 probe에서도 같은 확인을 넣을 수 있습니다.

### 측정 시작과 원시값 변환

![HDC1080 원시값을 물리값으로 바꾸는 과정](assets/3-hdc1080-conversion.svg)

ID 레지스터는 언제 읽어도 같은 값이 나오지만, 온도·습도는 그렇지 않습니다. 센서 안의 ADC(Analog-to-Digital Converter: 아날로그 전압을 디지털 숫자로 바꾸는 회로)가 **변환(conversion)**을 한 번 끝내야 값이 생깁니다. HDC1080은 이 변환을 마스터가 요청할 때만 합니다.

#### 측정 순서: 포인터 쓰기가 곧 "측정 시작" 명령

데이터시트 기준으로 설정 레지스터 0x02의 리셋 값은 0x1000입니다.

| 비트 | 이름 | 리셋 값 | 뜻 |
| --- | --- | --- | --- |
| 12 | MODE | 1 | 온도와 습도를 한 번에 차례로(온도 먼저) 측정 |
| 10 | TRES | 0 | 온도 분해능 14비트 |
| 9:8 | HRES | 00 | 습도 분해능 14비트 |

이 설정에서 측정은 다음 순서로 진행됩니다.

1. 마스터가 레지스터 포인터를 0x00(온도)으로 씁니다. HDC1080에서는 **포인터를 0x00으로 쓰는 동작 자체가 측정 시작(trigger)**입니다.
2. 센서가 온도를 변환하고(14비트 약 6.35 ms), 이어서 습도를 변환합니다(14비트 약 6.5 ms). 합계는 약 13 ms입니다.
3. 변환 중에 읽기 요청이 오면 센서는 주소 바이트에 NACK을 보냅니다. 클럭 스트레칭으로 기다리게 하지 않습니다.
4. 변환이 끝난 뒤 마스터가 읽기를 하면, 센서는 온도 2바이트와 습도 2바이트를 이어서 보냅니다.

`i2cget`은 "레지스터 번호 쓰기 → Repeated START → 읽기"를 한 번에 묶어 실행하므로, 쓰기와 읽기 사이에 기다릴 수가 없습니다. 그래서 바이트 단위로 통신을 직접 지정하는 `i2ctransfer`로 쓰기와 읽기를 두 번의 통신으로 나누고, 그 사이에 `sleep 0.02`(20 ms)를 넣었습니다.

#### 변환식이 이렇게 생긴 이유

데이터시트의 변환식은 다음과 같습니다.

```
온도(℃)  = 원시값 / 2^16 × 165 − 40
습도(%RH) = 원시값 / 2^16 × 100
```

- 2^16 = 65536은 16비트로 나타낼 수 있는 값의 개수입니다. 원시값을 65536으로 나누면 0 이상 1 미만의 비율, 즉 "전체 측정 범위 중 어디쯤인가"가 됩니다.
- 165는 온도 측정 범위의 폭입니다. 측정 범위가 −40 ℃ ~ 125 ℃이므로 125 − (−40) = 165입니다. 비율에 폭을 곱하고 시작점 −40을 더하면 온도가 됩니다.
- 습도는 범위가 0 ~ 100 %RH이므로 폭 100을 곱하고 시작점 0을 더합니다.

#### 하위 2비트는 예약 비트다

측정값은 16비트에 담겨 오지만 분해능은 14비트입니다. 위 14비트(bit 15~2)가 측정값이고, 아래 2비트(bit 1·0)는 예약(reserved)이라 0으로 옵니다. 그래서 원시값은 항상 4의 배수이고, 값이 바뀌는 최소 단위(1 LSB 단계)는 다음과 같습니다.

- 온도: 4 / 65536 × 165 ≈ 0.010 ℃
- 습도: 4 / 65536 × 100 ≈ 0.006 %RH

이것은 **분해능**(값을 얼마나 잘게 나타낼 수 있는가)입니다. **정확도**(실제 값과 얼마나 가까운가)와는 다릅니다. 데이터시트의 정확도는 온도 ±0.2 ℃, 습도 ±2 %RH(대표값)이므로, 0.01 ℃ 단위까지 표시되더라도 그 자릿수가 실제 온도를 그만큼 정확히 나타내는 것은 아닙니다.

#### 실습: 측정 한 번을 손으로 변환했다

```
$ i2ctransfer -y 1 w1@0x40 0x00 && sleep 0.02 && i2ctransfer -y 1 r4@0x40
0x68 0xac 0x9e 0x38
  │    │    │    └ 습도 LSB  0x38 = 0011 1000 → 하위 2비트 00
  │    │    └ 습도 MSB
  │    └ 온도 LSB  0xAC = 1010 1100 → 하위 2비트 00
  └ 온도 MSB
```

| 확인한 것 | 관찰 | 해석 |
| --- | --- | --- |
| 바이트 순서 | `i2ctransfer`는 받은 순서 그대로 출력 | MSB가 먼저이므로 0x68, 0xAC를 그대로 붙여 0x68AC |
| 온도 | 0x68AC = 26796 → 26796 / 65536 × 165 − 40 | 27.46 ℃ |
| 습도 | 0x9E38 = 40504 → 40504 / 65536 × 100 | 61.80 %RH |
| 예약 비트 | 두 LSB의 하위 2비트가 모두 0 | 14비트 측정값 형식과 일치 |

비교할 기준 온습도계가 없어서, 27.46 ℃가 실제 실내 온도와 얼마나 맞는지는 확인하지 못했습니다(정확도 검증 한계).

`i2cget`의 SMBus word 읽기와 달리, 여기서는 바이트를 뒤집을 필요가 없었습니다. 엔디언 문제는 센서가 아니라 "받은 바이트를 숫자로 묶는 쪽"의 규칙에서 생긴다는 것을 보여 줍니다.

### Device Tree — 스스로 알리지 못하는 하드웨어를 커널에 알려 주는 데이터

![Device Tree 노드가 드라이버 probe까지 가는 경로](assets/3-dt-to-probe.svg)

USB·PCIe 장치는 연결되면 제조사·제품 ID를 스스로 알려 주고, 커널은 그것으로 장치를 찾아냅니다(열거, enumeration). I2C 장치에는 이런 기능이 없습니다. 마스터가 주소를 불러야만 ACK할 뿐이라, 커널은 i2c-1의 0x40에 무엇이 있는지 스스로 알 수 없습니다.

Device Tree(DT)는 보드에 어떤 하드웨어가 어느 버스, 어느 주소에 있는지를 나무 구조로 적은 **하드웨어 기술 데이터**입니다. 실행되는 코드가 아니라, 커널이 부팅할 때 읽어 장치 객체를 만들고 드라이버와 매칭하는 데 쓰는 데이터입니다. DT가 없던 시절에는 보드마다 커널 C 코드(board file)에 장치 목록을 적었기 때문에, 보드가 바뀔 때마다 커널을 고쳐야 했습니다.

#### 구성 요소

| 요소 | 정의 |
| --- | --- |
| 노드(node) | 장치나 버스 하나를 나타내는 항목. `이름@단위주소` 형식. I2C 버스 노드의 자식 노드가 그 버스 위의 장치 |
| 속성(property) | 노드 안의 `이름 = 값`. 값은 문자열, 32비트 정수 배열(`< >`, 빅 엔디언으로 저장), 바이트 배열 등 |
| `compatible` | 어떤 하드웨어와 호환되는지를 `"제조사,모델"`로 적은 문자열 목록. 커널이 드라이버의 `of_match_table`과 비교하는 매칭 키 |
| `reg` | 부모 버스 기준의 주소. I2C 장치에서는 7비트 슬레이브 주소, 메모리 매핑 장치에서는 레지스터 주소와 크기 |
| `status` | `"okay"`면 사용, `"disabled"`면 무시. `dtparam=i2c_arm=on`이 바꾼 것이 i2c 노드의 이 값 |
| `#address-cells`, `#size-cells` | 자식 노드의 `reg`를 몇 개의 32비트 칸(주소 칸, 크기 칸)으로 읽을지 정하는 부모 쪽 규칙. I2C 버스는 `<1>`, `<0>` |
| 라벨, `&라벨` | `i2c_arm:`처럼 노드에 붙인 이름과 그 노드를 가리키는 참조. 경로를 몰라도 기존 노드를 지정할 수 있음 |
| `phandle` | 다른 노드가 이 노드를 숫자로 가리킬 때 쓰는 번호. `&라벨`은 컴파일되면 phandle 값이 됨 |

파일 형식은 사람이 쓰는 소스 `.dts`, `dtc`(Device Tree Compiler)가 컴파일한 이진 파일 `.dtb`(blob), 기존 `.dtb` 위에 덧붙이는 조각인 overlay `.dtbo`가 있습니다. Pi 펌웨어는 부팅 때 보드 전체를 기술한 기본 `.dtb`에 `config.txt`의 `dtoverlay=`로 지정된 `.dtbo`와 `dtparam=` 값을 병합해 커널에 넘깁니다. 그래서 기본 `.dtb`를 건드리지 않고 HDC1080 노드만 담은 overlay를 따로 만들 수 있습니다.

#### 노드 하나가 probe까지 가는 순서

1. I2C 컨트롤러 드라이버가 버스(i2c-1)를 등록하면, I2C 코어가 그 DT 노드의 자식 노드를 하나씩 읽어 `i2c_client`(버스 위 장치 하나를 나타내는 커널 객체)를 만듭니다. 이름은 `compatible`에서 제조사를 뺀 `hdc1080`, 주소는 `reg`의 0x40입니다.
2. 장치가 등록되면 커널이 사용자 공간에 uevent(장치 추가 알림)를 보냅니다. 여기에 `MODALIAS=of:N…T…Cti,hdc1080` 형식의 문자열이 들어 있습니다. MODALIAS는 이 장치를 맡을 모듈을 찾는 검색 키입니다.
3. udev(장치 이벤트를 처리하는 사용자 공간 데몬)가 이 키로 `modprobe`를 실행하고, modprobe는 `modules.alias`에서 패턴이 일치하는 모듈을 찾아 로드합니다. 이것이 모듈 자동 로드입니다.
4. I2C 버스가 장치의 `compatible`과 등록된 드라이버의 `of_match_table`을 비교해, 일치하면 그 드라이버의 `probe()`를 호출합니다.
5. probe가 성공하면 장치가 그 드라이버에 묶입니다(bind). 장치 하나에는 드라이버 하나만 묶입니다.

Phase 2의 ebchar는 실제 장치가 없어 `insmod`만으로 동작했지만, 하드웨어 드라이버는 이 매칭을 거쳐야 probe가 호출됩니다.

#### 헷갈리는 점: "노드", "버스", "찾는다"가 각각 두 가지 뜻이다

overlay 적용 결과를 "DT에 적은 노드로 장치가 생기고, compatible로 드라이버를 찾아 연결했다"고 요약하는 것은 맞습니다. 다만 그 안의 낱말이 각각 두 가지 뜻을 가지므로 구분해 둡니다.

| 낱말 | 여기서의 뜻 | 혼동하기 쉬운 다른 뜻 |
| --- | --- | --- |
| 노드 | DT 노드 `hdc1080@40`: 하드웨어를 기술한 데이터 항목. `/sys/firmware/devicetree/base` 아래 디렉터리로 보임 | 장치 노드(`/dev/…`): Phase 2의 문자 장치 파일. DT 노드가 생겨도 `/dev` 파일은 생기지 않으며, `/dev` 파일은 드라이버가 probe 안에서 문자 장치 등을 등록해야 생김 |
| 장치 | `i2c_client` `1-0040`: DT 노드를 읽어 I2C 코어가 만든 커널 객체. 드라이버가 없어도 존재 | 물리 센서 칩 자체 |
| 버스 | 커널의 버스 타입 `i2c_bus_type`: 장치와 드라이버 목록을 들고 둘을 짝지어 주는 소프트웨어 | 물리 I2C 버스(SDA·SCL 선). 매칭 과정에서는 선 위로 아무 신호도 오가지 않음. 실제 I2C 통신은 probe 안에서 드라이버가 처음 시작함 |
| 찾는다 | (1) modprobe가 MODALIAS와 alias를 비교해 **모듈 파일**을 찾아 커널에 로드(사용자 공간) | (2) 버스 타입이 `compatible`과 `of_match_table`을 비교해 **등록된 드라이버**와 장치를 짝지음(커널 안). 둘 다 compatible 문자열을 쓰지만 서로 다른 단계 |

실제 순서는 다음과 같습니다.

```
[펌웨어]  기본 DT + overlay 병합 → 커널에 전달
[커널]    i2c-designware 드라이버 probe → 어댑터 i2c-1 등록
          I2C 코어가 i2c-1 DT 노드의 자식 hdc1080@40을 읽음
          → i2c_client 1-0040 생성·등록 (장치 생김, 드라이버 없음)
          ├ 등록 순간 버스 타입이 이미 등록된 드라이버들과 비교 → 일치하는 것 없음
          └ uevent(MODALIAS=of:Nhdc1080T(null)Cti,hdc1080) 발송
[udev]    modprobe → alias 일치 → hdc100x.ko 로드
[커널]    hdc100x가 드라이버로 등록(i2c_add_driver)
          → 버스 타입이 아직 드라이버 없는 장치들과 비교 → 1-0040과 compatible 일치
          → hdc100x의 probe(1-0040) 호출 → 성공 → bind (driver 링크 생김)
```

장치와 드라이버 중 어느 쪽이 먼저 등록되든 버스 타입은 "나중에 등록된 쪽"을 기준으로 다시 비교합니다. 장치가 먼저면 드라이버 등록 때, 드라이버가 먼저면 장치 등록 때 짝이 지어집니다.

#### 헷갈리는 점: 모듈, 드라이버, DT 노드, 장치, /dev 장치 노드

![모듈, 드라이버, DT 노드, 장치, /dev 장치 노드의 위치와 관계](assets/3-module-driver-device.svg)

다섯 가지는 **존재하는 곳**이 다릅니다. 디스크의 파일, 펌웨어가 넘긴 데이터, 커널 메모리의 객체, 사용자 프로그램이 여는 파일입니다. 이름이 비슷해도 위치가 다르면 다른 것입니다.

| | 정의 | 존재하는 곳 | 지금 보드의 실제 예 | 누가 만드나 |
| --- | --- | --- | --- | --- |
| ① 모듈 | 커널에 나중에 넣을 수 있게 포장한 코드 묶음. 디스크에서는 `.ko` 파일, 로드되면 커널 메모리의 모듈 | 디스크 → (로드 후) 커널 메모리 | `/lib/modules/…/hdc100x.ko.xz`, `lsmod`의 `hdc100x` | 커널 빌드가 파일을 만들고, `insmod`/`modprobe`가 로드 |
| ② 드라이버 | 특정 종류의 장치를 다루는 방법(어떤 장치와 맞는지, probe·remove 등)을 담아 버스에 등록한 커널 객체. I2C에서는 `struct i2c_driver` | 커널 메모리 | `/sys/bus/i2c/drivers/hdc100x` | 모듈의 init 함수가 `i2c_add_driver()`로 등록 |
| ③ DT 노드 | 하드웨어가 어디에 무엇으로 있는지 적은 **기술 데이터** | 펌웨어가 넘긴 DT (`/sys/firmware/devicetree/base`) | `…/i2c@74000/hdc1080@40` | overlay를 병합한 펌웨어 |
| ④ 장치 | 실제 하드웨어 하나를 커널 안에서 나타내는 객체. I2C에서는 `struct i2c_client` | 커널 메모리 | `/sys/bus/i2c/devices/1-0040` | I2C 코어가 ③을 읽어 생성. 드라이버 없이도 존재 |
| ⑤ /dev 장치 노드 | 사용자 프로그램이 `open()`하는 장치 파일(major:minor) | 사용자 공간에서 보이는 파일 시스템 | Phase 2의 `/dev/ebchar0`. HDC1080용은 아직 없음 | 드라이버가 probe(또는 init) 안에서 문자 장치 등을 등록하면 생김 |

관계는 다음과 같습니다.

- ①과 ②: 모듈은 포장, 드라이버는 내용물입니다. `hdc100x.ko`라는 모듈 안에 `hdc100x`라는 드라이버가 들어 있고, 모듈이 로드될 때 init 함수가 드라이버를 버스에 등록합니다. Phase 1의 hello 모듈처럼 드라이버가 없는 모듈도 있고, 커널에 처음부터 포함되어(built-in) 모듈 없이 존재하는 드라이버도 있습니다.
- ③과 ④: DT 노드는 "여기 이런 장치가 있다"는 기록이고, 장치는 그 기록을 보고 커널이 만든 객체입니다. 기록(③)이 있으면 장치(④)가 생기고, 장치는 드라이버가 없어도 존재합니다.
- ②와 ④: 버스 타입이 `compatible`로 짝을 지어 probe를 호출하고, 성공하면 묶입니다(bind). sysfs에서는 장치 디렉터리의 `driver` 링크로 보입니다.
- ⑤: 묶인 드라이버가 probe에서 사용자용 입구를 등록해야 생깁니다. 그래서 "장치 노드"라는 이름이 ③ DT 노드와 비슷해도, ⑤는 DT와 직접 관계가 없습니다.

Phase 2의 비유로 이어 보면, 모듈은 기술자를 실어 오는 운반 상자, 드라이버는 기술자, 장치는 처리할 일 카드, 버스는 카드와 기술자를 짝지어 주는 중개소입니다. 여기에 DT 노드는 "일 카드를 만들라고 미리 적어 둔 작업 명세서", /dev 장치 노드는 "기술자가 일을 맡은 뒤 손님에게 열어 주는 창구"에 해당합니다.

Phase 2의 ebchar는 ③이 없고 버스 짝짓기도 없었습니다. 모듈 init 함수가 ④ `ebchar0`을 `device_create()`로 직접 만들었고, 그때 ⑤ `/dev/ebchar0`도 함께 생겼습니다. Phase 3의 HDC1080은 ③ → ④가 먼저 생기고, ②가 짝지어진 뒤에야 ⑤를 만들 수 있다는 점이 다릅니다.

#### 실습: 켜 둔 i2c-1 노드를 sysfs에서 읽었다

커널이 받은 DT는 `/sys/firmware/devicetree/base`(별칭 `/proc/device-tree`) 아래에 노드는 디렉터리, 속성은 파일로 보입니다. i2c-1 버스의 `of_node` 링크를 따라가 그 버스를 만든 노드를 찾았습니다.

```
$ N=$(readlink -f /sys/bus/i2c/devices/i2c-1/of_node); echo $N
/sys/firmware/devicetree/base/axi/pcie@1000120000/rp1/i2c@74000
                              │   │                 │   └ RP1 안 I2C 컨트롤러, 단위 주소 0x74000
                              │   │                 └ RP1 칩
                              │   └ PCIe 컨트롤러 (SoC와 RP1을 잇는 연결)
                              └ SoC 내부 버스

$ ls $N
clock-frequency  compatible               i2c-scl-rising-time-ns  name     pinctrl-0      reg
clocks           i2c-scl-falling-time-ns  interrupts              phandle  pinctrl-names  status

$ tr '\0' '\n' < $N/compatible
snps,designware-i2c
$ tr '\0' '\n' < $N/status
okay
```

| 확인한 것 | 관찰 | 해석 |
| --- | --- | --- |
| 노드 경로 | `axi/pcie@…/rp1/i2c@74000` | 헤더 I2C 컨트롤러가 PCIe 너머 RP1 안에 있다는 구조가 DT 경로에 그대로 나타남 |
| `compatible` | `snps,designware-i2c` | 이 문자열로 `i2c-designware` 드라이버가 매칭되어, 버스 이름이 `Synopsys DesignWare I2C adapter`가 됨 |
| `status` | `okay` | `dtparam=i2c_arm=on`이 적용된 결과 |
| `clock-frequency` | 파일 존재 | SCL 클럭 주파수(Hz) |
| `i2c-scl-rising/falling-time-ns` | 파일 존재 | SCL 상승·하강 시간. pull-up과 선 정전 용량이 만드는 상승 시간을 컨트롤러가 타이밍 계산에 반영 |
| `pinctrl-0`, `pinctrl-names` | 파일 존재 | 핀 다중화(pin multiplexing) 설정 참조. GPIO2·3을 SDA·SCL 기능으로 바꾸는 설정을 가리킴 |
| `interrupts`, `clocks` | 파일 존재 | 컨트롤러가 쓰는 인터럽트 번호와 입력 클럭 |
| 자식 노드 | 없음 | 아직 HDC1080을 기술하지 않았으므로 정상 |

DT 문자열 속성은 끝에 NUL(`\0`)이 붙고, 문자열 목록은 NUL로 구분됩니다. `tr '\0' '\n'`은 NUL을 줄바꿈으로 바꿔 읽기 쉽게 합니다.

#### 실습: hdc100x 모듈이 알고 있는 장치 이름

```
$ modinfo -F alias hdc100x
i2c:hdc1080                ← i2c_device_id 표의 이름. DT 없이 이름으로 만든 장치와 매칭
...
of:N*T*Cti,hdc1080C*       ← DT 매칭 패턴. N=노드 이름, T=device_type, C=compatible
of:N*T*Cti,hdc1080            * = 아무 문자열. C* 쪽은 compatible이 여러 개일 때
...
acpi*:TXNW1010:*           ← x86 등에서 쓰는 ACPI 매칭
```

hdc100x는 `ti,hdc1080`을 포함한 HDC100x 계열 다섯 모델의 패턴을 갖고 있습니다. 따라서 DT에 `compatible = "ti,hdc1080"` 노드를 넣으면 uevent의 MODALIAS가 `of:N*T*Cti,hdc1080` 패턴과 일치하고, udev가 hdc100x를 자동으로 로드합니다. 우리 드라이버가 같은 장치를 맡으려면 이 자동 로드를 먼저 막아야 합니다.

### Device Tree overlay — 기본 DT를 고치지 않고 노드를 덧붙인다

overlay는 기본 `.dtb` 위에 병합되는 DT 조각입니다. 소스는 `kernel/phase3/hdc1080/envirobot-hdc1080-overlay.dts`이고, Pi에서 `dtc`로 `.dtbo`를 만들어 `/boot/firmware/overlays/`에 두고 `config.txt`에 `dtoverlay=envirobot-hdc1080`을 추가해 적용합니다.

```dts
/dts-v1/;                          // DTS 문법 버전. 모든 .dts의 첫 줄
/plugin/;                          // overlay 표시. 기본 DT의 라벨 참조를 미해결로 남겨도 됨

/ {
	compatible = "brcm,bcm2712";   // 대상 SoC 표시

	fragment@0 {                   // overlay의 단위: 어디에(target) + 무엇을(__overlay__)
		target = <&i2c_arm>;       // 헤더 I2C 버스 라벨. 모델마다 다른 경로 대신 사용
		__overlay__ {
			#address-cells = <1>;  // 자식 reg = 주소 1칸
			#size-cells = <0>;     //           크기 없음

			hdc1080@40 {           // 노드 이름@reg. 매칭에는 쓰이지 않음
				compatible = "ti,hdc1080";
				reg = <0x40>;
			};
		};
	};
};
```

#### 라벨 참조가 부팅 때 연결되는 순서

1. 컴파일 시점에 dtc는 `i2c_arm`이 어떤 노드인지 모릅니다. 기본 DT는 이 파일에 없기 때문입니다.
2. `/plugin/`이 있으므로 dtc는 오류 대신 `target` 자리를 `0xffffffff`(미정)로 두고, `__fixups__`에 "`i2c_arm` 라벨을 `/fragment@0`의 `target` 속성 0번째 칸에 채워 넣을 것"이라고 기록합니다.
3. 부팅 때 펌웨어는 기본 DT의 `__symbols__`(라벨 → 노드 경로 표)에서 `i2c_arm`을 찾고, 그 노드의 phandle 값을 `target`에 채웁니다.
4. 펌웨어가 `__overlay__`의 내용을 대상 노드에 병합한 DT를 커널에 넘깁니다.

`&i2c_arm { … };`처럼 짧게 쓰는 문법도 컴파일하면 같은 fragment 구조가 됩니다.

`#address-cells`·`#size-cells`는 DT 규격상 `reg`를 가진 자식이 있는 노드에 있어야 하는 속성입니다. Pi 5 기본 DT의 i2c@74000 노드에는 이 둘이 없었고(overlay 적용 전 `ls` 결과), overlay가 적용된 뒤에야 나타났습니다. overlay에서 빼면 dtc가 `reg` 형식을 판단할 수 없다는 경고를 냅니다.

`status`는 넣지 않았습니다. `status`가 없는 노드는 `okay`로 취급되고, 버스 노드는 이미 `dtparam=i2c_arm=on`이 켜고 있습니다.

#### 실습: overlay를 컴파일하고 미해결 참조를 확인했다

```
$ tr '\0' '\n' < /proc/device-tree/__symbols__/i2c_arm
/axi/pcie@1000120000/rp1/i2c@74000          ← 라벨이 앞에서 찾은 i2c-1 노드를 가리킴

$ dtc -@ -I dts -O dtb -o envirobot-hdc1080.dtbo envirobot-hdc1080-overlay.dts
(출력 없음)

$ dtc -I dtb -O dts envirobot-hdc1080.dtbo    ← 이진 파일을 다시 소스 형식으로 풀어 봄
        fragment@0 {
                target = <0xffffffff>;          ← 아직 채워지지 않은 자리
        ...
        __fixups__ {
                i2c_arm = "/fragment@0:target:0";   ← 부팅 때 채울 위치
        };
```

#### 실습: overlay 적용 후 장치는 생겼고, 기존 드라이버가 먼저 붙었다

`.dtbo`를 `/boot/firmware/overlays/`에 복사하고, `config.txt`를 백업한 뒤 마지막 `[all]` 구역에 `dtoverlay=envirobot-hdc1080`을 추가하고 재부팅했습니다.

```
$ ls $(readlink -f /sys/bus/i2c/devices/i2c-1/of_node)
'#address-cells'  '#size-cells'  hdc1080@40  ...   ← overlay가 병합됨
$ ls /sys/bus/i2c/devices/
1-0040  i2c-1  i2c-13  i2c-14                       ← "버스 번호-주소" 형식의 i2c_client
$ cat /sys/bus/i2c/devices/1-0040/name /sys/bus/i2c/devices/1-0040/modalias
hdc1080                                             ← compatible에서 제조사를 뺀 이름
of:Nhdc1080T(null)Cti,hdc1080                       ← N=노드 이름, T=device_type(없음), C=compatible
$ lsmod | grep hdc
hdc100x                49152  0
industrialio_triggered_buffer    49152  1 hdc100x
industrialio          131072  3 hdc100x,industrialio_triggered_buffer,kfifo_buf
$ readlink /sys/bus/i2c/devices/1-0040/driver
../../../../../../../bus/i2c/drivers/hdc100x
$ i2cdetect -y 1 0x40 0x40
40: UU
```

| 확인한 것 | 관찰 | 해석 |
| --- | --- | --- |
| DT 병합 | `hdc1080@40`, `#address-cells`, `#size-cells` 추가 | 펌웨어가 `__fixups__`를 풀어 overlay를 i2c@74000에 병합 |
| 장치 생성 | `1-0040`, 이름 `hdc1080` | I2C 코어가 자식 노드로 `i2c_client`를 만듦 |
| 검색 키 | `of:Nhdc1080T(null)Cti,hdc1080` | hdc100x의 alias `of:N*T*Cti,hdc1080`과 일치 |
| 자동 로드 | `hdc100x`와 의존 모듈 `industrialio`(IIO 서브시스템) 등이 로드됨 | udev가 MODALIAS로 modprobe를 실행 |
| 바인딩 | `driver` → `drivers/hdc100x`, `i2cdetect`가 `UU` | 장치가 hdc100x에 묶임. 우리 드라이버는 이 장치에 probe될 수 없음 |

`lsmod`의 셋째 열은 그 모듈을 사용 중인 다른 모듈 수입니다. hdc100x는 0, `industrialio`는 hdc100x 등 3개가 사용 중입니다. hdc100x는 측정값을 IIO(Industrial I/O: 센서·ADC용 커널 서브시스템) 인터페이스로 내보내므로 이 모듈들이 함께 로드됩니다.

## 문제와 해결

### 기존 hdc100x 드라이버가 HDC1080을 먼저 차지함

- 환경: Raspberry Pi 5, Raspberry Pi OS(Debian 13), 커널 `6.18.50+rpt-rpi-2712`, `dtparam=i2c_arm=on`, overlay `envirobot-hdc1080`(`compatible = "ti,hdc1080"`, `reg = <0x40>`)
- 증상: 재부팅 후 우리 드라이버를 올리기 전에 이미 `hdc100x`가 로드되어 있고, `1-0040/driver`가 `hdc100x`를 가리키며, `i2cdetect`에서 0x40이 `UU`로 표시됨
- 원인(확인됨): 장치의 MODALIAS `of:Nhdc1080T(null)Cti,hdc1080`이 커널에 기본 포함된 `hdc100x.ko`의 alias `of:N*T*Cti,hdc1080`과 일치해 udev가 자동 로드했고, 장치 하나에는 드라이버 하나만 묶이므로 우리 드라이버의 probe 기회가 없어짐
- 확인 과정: `modinfo -F alias hdc100x`, `cat …/1-0040/modalias`, `lsmod | grep hdc`, `readlink …/1-0040/driver`, `i2cdetect -y 1 0x40 0x40`
- 해결과 이유: `/etc/modprobe.d/envirobot-blacklist-hdc100x.conf`에 `blacklist hdc100x` 한 줄을 두었습니다. blacklist는 modprobe가 alias로 들어온 로드 요청(udev의 자동 로드)만 무시하게 하고, 이름을 직접 지정한 `modprobe hdc100x`는 막지 않습니다. DT의 표준 바인딩 `ti,hdc1080`은 그대로 두고 자동 로드 경로 하나만 끊는 방법이라 골랐습니다(다른 선택지는 "결정과 주의점" 참고).
- 재검증: 재부팅 후 장치는 남고 드라이버만 묶이지 않았습니다.

```
$ ls /sys/bus/i2c/devices/
1-0040  i2c-1  i2c-13  i2c-14          ← 장치는 DT 노드로부터 그대로 생성됨
$ lsmod | grep hdc
(출력 없음)                              ← udev의 자동 로드가 막힘
$ readlink /sys/bus/i2c/devices/1-0040/driver; echo "종료 코드: $?"
종료 코드: 1                             ← driver 링크 없음 = 어떤 드라이버에도 묶이지 않음
$ i2cdetect -y -r 1 0x40 0x40
40: 40                                   ← 묶인 드라이버가 없어 검사됨(UU 아님), 센서 ACK
```

## 결정과 주의점

- 모듈 VCC는 Pi 3.3 V(물리 핀 1)에 연결합니다. 이 모듈에는 레귤레이터가 없고 pull-up이 VCC에 붙어 있으므로, 5 V를 주면 Pi GPIO에 5 V 신호가 들어갑니다. 물리 핀 1과 2(5 V)는 붙어 있으니 전원을 넣기 전에 다시 확인합니다.
- 배선은 전원을 완전히 끈 상태(종료 후 어댑터 분리)에서 합니다.
- `config.txt`를 고치기 전에는 날짜를 붙인 복사본을 만듭니다. 부팅이 안 되면 SD 카드를 PC에 꽂아 `bootfs`에서 복사본으로 되돌립니다. 그래도 안 되면 PC에 백업한 전체 이미지를 Raspberry Pi Imager의 "사용자 정의 사용"으로 기록합니다.
- 버스 검사는 필요한 주소만 합니다(`i2cdetect -y 1 0x40 0x40`). 아무 주소에나 말을 거는 전체 검사는 일부 장치의 상태를 바꿀 수 있습니다.
- 커널에는 이미 HDC1080용 드라이버 `hdc100x`가 모듈(`CONFIG_HDC100X=m`)로 들어 있고, alias에 `of:N*T*Cti,hdc1080`이 있어 DT 노드가 생기면 자동 로드됩니다. 우리 드라이버와 겹치지 않게 하는 방법으로 다음 셋을 비교해 **blacklist**를 골랐습니다.
  - blacklist(선택): DT는 표준 바인딩 `ti,hdc1080`을 그대로 쓰고, `/etc/modprobe.d/`의 설정 한 줄로 hdc100x 자동 로드만 막습니다. 파일을 지우면 원래대로 돌아가고, AOSP로 옮길 때는 커널 설정에서 `CONFIG_HDC100X`를 빼는 것으로 같은 결정을 반영할 수 있습니다.
  - 자체 compatible(`envirobot,hdc1080` 등): 시스템 설정은 바꾸지 않지만, 공식 바인딩이 아닌 임의 제조사 접두사를 쓰게 됩니다.
  - 기존 hdc100x 사용: 바로 동작하지만, 직접 `i2c_driver`를 구현한다는 3.1 목표와 맞지 않습니다.
- overlay는 라벨 `i2c_arm`을 대상으로 합니다. Pi 기본 DT가 모델과 관계없이 헤더 I2C 버스에 붙여 두는 라벨이라, 노드 경로(`axi/pcie@…/rp1/i2c@74000`)를 직접 적지 않아도 됩니다.

## 사용한 명령어

| 명령 | 하는 일 | 되돌리기 |
| --- | --- | --- |
| `cat /sys/bus/i2c/devices/i2c-13/name` | 그 버스를 만든 컨트롤러의 이름을 sysfs에서 읽음 | — |
| `grep HDC100X /boot/config-$(uname -r)` | 실행 중인 커널의 빌드 설정에서 HDC100x 드라이버 포함 여부 확인. `$(...)`는 괄호 안 명령의 출력으로 바뀜 | — |
| `modinfo hdc100x` | 모듈 파일의 경로·설명·지원 장치 목록 표시 | — |
| `sudo cp /boot/firmware/config.txt /boot/firmware/config.txt.bak-20261120` | 부팅 설정 복사본 생성 | 복사본 삭제 |
| `sudo sed -i 's/^#dtparam=i2c_arm=on/dtparam=i2c_arm=on/' /boot/firmware/config.txt` | 줄 맨 앞(`^`)의 `#`을 지워 헤더 I2C를 켬. `-i`는 파일을 직접 수정 | 복사본으로 덮어쓰고 재부팅 |
| `pinout` | 40핀 배치를 그림으로 표시 | — |
| `i2cdetect -y 1 0x40 0x40` | i2c-1에서 0x40 한 주소만 검사. `40` = 응답, `--` = 무응답, `UU` = 커널 드라이버가 사용 중 | — |
| `i2cget -y 1 0x40 0xfe w` | 장치 0x40의 레지스터 0xFE를 2바이트(SMBus word)로 읽음. `-y`는 확인 질문 생략 | — |
| `i2ctransfer -y 1 w1@0x40 0x00 && sleep 0.02 && i2ctransfer -y 1 r4@0x40` | 포인터 0x00을 써서 측정을 시작하고(`w1@0x40` = 0x40에 1바이트 쓰기), 20 ms 기다린 뒤 4바이트를 읽음(`r4@0x40`). `&&`는 앞 명령이 성공했을 때만 다음 명령 실행 | — (측정만 하고 설정은 바꾸지 않음) |
| `N=$(readlink -f /sys/bus/i2c/devices/i2c-1/of_node)` | i2c-1 버스를 만든 DT 노드의 실제 경로를 변수 `N`에 저장. `readlink -f`는 링크를 끝까지 따라감 | — |
| `tr '\0' '\n' < $N/compatible` | DT 문자열 속성의 NUL 구분자를 줄바꿈으로 바꿔 출력 | — |
| `modinfo -F alias hdc100x` | 모듈이 자동 로드될 때 비교되는 alias 패턴만 출력 | — |
| `dtc -@ -I dts -O dtb -o envirobot-hdc1080.dtbo envirobot-hdc1080-overlay.dts` | overlay 소스를 이진 `.dtbo`로 컴파일. `-@`는 라벨 정보 포함 | — (파일 생성) |
| `echo 'dtoverlay=envirobot-hdc1080' \| sudo tee -a /boot/firmware/config.txt` | 부팅 설정 끝(`[all]` 구역)에 overlay 적용 줄 추가. `tee -a`는 파일 끝에 덧붙임 | 백업한 `config.txt`로 복원, `/boot/firmware/overlays/envirobot-hdc1080.dtbo` 삭제 후 재부팅 |
| `echo 'blacklist hdc100x' \| sudo tee /etc/modprobe.d/envirobot-blacklist-hdc100x.conf` | hdc100x의 alias 기반 자동 로드를 막는 modprobe 설정 생성 | 그 파일 삭제 후 재부팅 |
| `i2cdetect -y -r 1 0x40 0x40` | 0x40 한 주소를 1바이트 읽기 방식(`-r`)으로 검사 | — |
