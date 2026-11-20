# Phase 2-3 — sysfs와 디바이스 모델

## 배운 내용

### 장치, 드라이버, 버스, 모듈 — 각자 맡은 역할

![장치, 드라이버, 버스, 모듈의 역할](assets/2-driver-device-bus.svg)

네 단어가 서로 비슷하게 들리지만 맡은 일이 다릅니다. 회사에 비유하면 장치는 "처리해야 할 일 카드", 드라이버는 "그 일을 할 줄 아는 기술자", 버스는 "카드와 기술자를 짝지어 주는 중개소", 모듈은 "기술자를 실어 오는 운반 상자"입니다.

| 이름 | 커널 안의 정체 | 한 줄 설명 | EnviroBot의 예 |
| --- | --- | --- | --- |
| 장치 (device) | `struct device` | "이런 장치가 여기 있다"는 커널 명부의 카드. 하드웨어 자체가 아니라 그 하드웨어에 대한 기록 | I2C 1번 버스 주소 0x76의 온도 센서, `ebchar0` |
| 드라이버 (driver) | `struct device_driver` (I2C면 `struct i2c_driver`) | "나는 이런 장치를 다룰 줄 안다"는 코드와 그 지원 목록 | Phase 3에서 만들 센서 드라이버 |
| 버스 (bus) | `struct bus_type` | 장치 카드와 드라이버를 비교해 짝을 지어 주는 중개자 | i2c 버스, platform 버스 |
| 커널 모듈 (module) | `*.ko` 파일 | 코드를 실행 중인 커널에 나중에 넣는 포장 단위 | `hello.ko`, `ebchar.ko`, 센서 드라이버 `.ko` |

#### 드라이버와 모듈은 다른 축의 이야기다

가장 많이 헷갈리는 부분입니다. **드라이버는 "무슨 일을 하는 코드인가"**, **모듈은 "그 코드를 커널에 어떻게 넣는가"** 입니다.

| | 모듈로 넣음 (`.ko`, `insmod`) | 커널에 처음부터 포함 (built-in) |
| --- | --- | --- |
| 드라이버 코드 | 센서 드라이버를 `.ko`로 빌드해 로드 | Pi의 SD 카드 드라이버처럼 부팅에 꼭 필요한 드라이버 |
| 드라이버가 아닌 코드 | `hello.ko` (아무 장치도 다루지 않음) | 커널 본체의 일반 기능 |

그래서 "모듈 = 드라이버"가 아닙니다. 모듈 안에 드라이버가 들어 있는 경우가 많을 뿐이고, 같은 드라이버도 커널 설정에 따라 모듈로 만들 수도, 커널에 넣을 수도 있습니다. `lsmod`는 모듈로 들어온 것만 보여 줍니다.

#### 버스가 하는 일: 짝짓기와 probe

Phase 3의 센서를 예로 들면, 다음 순서로 연결됩니다.

1. 부팅할 때 커널이 Device Tree(보드에 어떤 장치가 어디에 붙어 있는지 적은 설명서)를 읽고, "i2c 1번 버스의 주소 0x76에 compatible이 `...`인 센서가 있다"는 **장치 카드**를 i2c 버스에 등록합니다.
2. `insmod 센서.ko`를 하면 모듈의 init 함수가 "나는 compatible이 `...`인 장치를 다룬다"는 **드라이버**를 i2c 버스에 등록합니다.
3. i2c 버스가 둘을 비교합니다. compatible이 같으면 드라이버의 `probe()` 함수를 불러 "이 장치를 맡아라"라고 알려 줍니다.
4. 드라이버는 `probe()` 안에서 센서를 초기화하고, 사용자에게 보일 입구(장치 노드나 sysfs 속성)를 만듭니다. 이때 `/sys`의 장치 디렉터리에 `driver` 링크가 생깁니다.

1과 2의 순서는 상관없습니다. 어느 쪽이 나중에 등록되든 그때 버스가 다시 비교합니다. 그래서 드라이버를 먼저 올려 두고 USB 장치를 나중에 꽂아도 연결됩니다. 버스가 없다면 드라이버가 "내 장치가 어디 있지?"를 직접 찾아다녀야 하고, 장치가 늦게 나타나는 경우를 따로 처리해야 합니다.

`probe()`의 짝은 `remove()`입니다. 장치가 사라지거나 드라이버가 내려갈 때 불려, probe에서 만든 것을 정리합니다. 모듈의 init/exit은 "모듈이 들어오고 나갈 때" 한 번씩 불리고, probe/remove는 "장치 하나와 짝이 지어지고 풀릴 때"마다 불립니다. 같은 드라이버가 센서 두 개를 맡으면 probe가 두 번 불립니다.

#### ebchar는 버스를 건너뛰었다

ebchar는 모듈의 init 함수에서 `device_create()`로 장치 카드를 **직접** 만들었습니다. 드라이버 객체를 버스에 등록하지도, 매칭을 거치지도, `probe()`를 받지도 않았습니다. 그래서 `/sys/devices/virtual/` 아래에 놓이고 `driver` 링크가 없습니다.

여기서 "드라이버"라는 말이 두 가지 뜻으로 쓰입니다. ebchar는 "장치를 다루는 코드"라는 일상적인 뜻으로는 드라이버이지만, 커널 디바이스 모델의 "버스에 등록된 driver 객체"는 아닙니다. 하드웨어 없이 문자 장치의 동작만 배우는 실습이라 버스를 쓰지 않았고, 실제 하드웨어를 다루는 Phase 3부터는 버스 매칭 방식으로 만듭니다.

#### ebchar는 장치인가, 드라이버인가

둘 다 만들었습니다. 이름으로 구분하면 쉽습니다. **`ebchar`는 드라이버(모듈)의 이름**이고, **`ebchar0`은 그 드라이버가 만든 장치의 이름**입니다.

| 만든 것 | 무엇인가 | 확인하는 곳 |
| --- | --- | --- |
| `ebchar.c` | 장치를 다루는 코드. `file_operations`(open/read/write/ioctl)가 들어 있음 | 저장소 소스 |
| `ebchar.ko` | 그 코드를 담은 커널 모듈(운반 상자) | `lsmod`의 `ebchar`, `/sys/module/ebchar` |
| `ebchar0` | 모듈이 로드될 때 init 함수가 `device_create()`로 만든 장치 카드 | `/sys/devices/virtual/ebchar/ebchar0` |
| `/dev/ebchar0` | 그 장치에 들어가는 입구(장치 노드). udev가 만듦 | `ls -l /dev/ebchar0` |

`ebchar0`은 하드웨어가 없는 **가상 장치**입니다. 실제 장치였다면 센서나 이더넷 칩이 있을 자리에, 드라이버 안의 256바이트 메모리 버퍼가 있을 뿐입니다.

보통은 장치 카드(Device Tree나 USB 연결로 생김)와 드라이버가 따로 오고 버스가 둘을 짝지어 줍니다. ebchar는 다룰 하드웨어가 없으니, 드라이버가 자기가 맡을 장치 카드를 스스로 만들어 붙인 경우입니다. 비유하면 기술자가 출근하면서 자기가 처리할 일 카드를 직접 써서 붙인 것과 같습니다. 그래서 모듈을 내리면(`rmmod`) 장치 `ebchar0`과 `/dev/ebchar0`도 함께 사라집니다.

### sysfs와 디바이스 모델

![디바이스 모델과 sysfs](assets/2-device-model.svg)

커널은 장치, 드라이버, 버스를 따로따로 흩어 두지 않고 하나의 틀(디바이스 모델)로 관리합니다. sysfs는 이 틀을 `/sys` 아래의 디렉터리와 파일로 보여 주는 가상 파일 시스템입니다. `/proc`처럼 디스크에 없고, 읽는 순간 커널이 내용을 만듭니다. Phase 1의 `/sys/module/hello/parameters/count`도 sysfs였습니다.

#### device, driver, bus

| 개념 | 뜻 | 예 |
| --- | --- | --- |
| device | 커널이 관리하는 장치 하나 | Pi의 이더넷 컨트롤러, `ebchar0` |
| driver | 장치를 동작시키는 코드 | 이더넷 드라이버, ebchar 모듈 |
| bus | 장치가 연결된 방식. 장치와 드라이버를 짝지어 줌 | platform, i2c, spi, usb |
| class | 장치를 "무엇을 하는가"로 묶은 분류 | net, input, ebchar |

버스가 있는 이유는 **매칭** 때문입니다. 장치(예: I2C 주소 0x76의 센서)와 드라이버(예: 그 센서용 드라이버)가 각각 등록되면, 버스가 둘을 비교해 맞는 짝을 찾고 드라이버의 `probe()` 함수를 부릅니다. 드라이버가 장치를 직접 찾아다니지 않아도 되므로, 장치가 나중에 붙어도(USB 꽂기 등) 같은 방식으로 연결됩니다. 이 매칭은 Phase 3.1의 Device Tree와 I2C 드라이버에서 직접 구현합니다.

ebchar는 버스를 거치지 않았습니다. 드라이버가 `device_create()`로 장치를 직접 만들었기 때문에, 매칭도 `probe()`도 없고 `driver` 링크도 없습니다. 그래서 `/sys/devices/virtual/` 아래에 놓입니다.

#### /sys의 세 갈래

| 경로 | 무엇으로 묶었나 | 내용 |
| --- | --- | --- |
| `/sys/devices` | 실제 위치(계층) | 장치 디렉터리의 진짜 위치. 부모 장치 아래 자식 장치 |
| `/sys/bus/<버스>/` | 연결 방식 | `devices/`(장치 목록), `drivers/`(드라이버 목록) |
| `/sys/class/<분류>/` | 기능 | 같은 기능의 장치 링크 |
| `/sys/dev/char/<major:minor>` | 장치 번호 | 번호로 장치 디렉터리를 찾는 링크 |

실제 디렉터리는 `/sys/devices`에만 있고, 나머지는 그곳을 가리키는 심볼릭 링크입니다. 같은 장치를 여러 방향에서 찾을 수 있게 한 것입니다.

#### 실습: ebchar0과 eth0을 /sys에서 비교

| 확인한 것 | 관찰 | 해석 |
| --- | --- | --- |
| `/sys/class/ebchar/` | `ebchar0 -> ../../devices/virtual/ebchar/ebchar0` | `/sys/class`의 항목은 실제 디렉터리를 가리키는 링크입니다 |
| ebchar0 디렉터리 | `dev  len  power  subsystem  uevent` | `driver`가 없습니다. 버스 매칭 없이 직접 만든 장치이기 때문입니다 |
| `dev`, `uevent` | `509:0` / `MAJOR=509`, `MINOR=0`, `DEVNAME=ebchar0` | udev가 `/dev/ebchar0`을 만들 때 받은 정보입니다 |
| `/sys/dev/char/509:0` | `/sys/devices/virtual/ebchar/ebchar0` | 번호로 찾아도 같은 실제 디렉터리로 갑니다 |
| `/sys/bus` | `platform`, `i2c`, `spi`, `usb`, `gpio`, `pci` 등 | 이 커널이 아는 연결 방식 목록입니다. Phase 3의 센서는 `i2c`, PCA9685도 `i2c`를 씁니다 |
| eth0의 실제 장치 | `/sys/devices/platform/axi/1000120000.pcie/1f00100000.ethernet` | `virtual`이 아니라 실제 하드웨어 계층 아래에 있습니다 |
| 그 장치의 `subsystem` | `/sys/bus/platform` | platform 버스에 속한 장치입니다 |
| 그 장치의 `driver` | `/sys/bus/platform/drivers/macb` | platform 버스가 `macb` 드라이버와 짝을 지었습니다. ebchar0에는 없던 링크입니다 |

#### driver 링크가 뜻하는 것

장치 디렉터리의 `driver` 링크는 **"이 장치를 어느 드라이버가 맡았는가"** 를 적어 둔 표시입니다. 버스가 장치와 드라이버를 짝지어 `probe()`가 성공하면 커널이 이 링크를 만들고, 짝이 풀리면 지웁니다.

- eth0의 하드웨어 장치: `driver → /sys/bus/platform/drivers/macb`. platform 버스가 `macb`와 짝지어 줬다는 뜻입니다.
- ebchar0: `driver` 없음. 버스가 짝지어 준 담당자가 없다는 뜻입니다. ebchar 드라이버가 장치 카드를 직접 만들었을 뿐, 버스를 거친 짝짓기는 없었습니다.

장치 디렉터리에 `driver` 링크가 없는 실제 하드웨어 장치를 보면 "장치는 있는데 맡을 드라이버를 못 찾았다"는 뜻이 됩니다. Phase 3에서 센서가 동작하지 않을 때 가장 먼저 확인할 곳입니다.

#### eth0 경로 읽는 법

```
/sys/devices/platform/axi/1000120000.pcie/1f00100000.ethernet
             │        │   │               └ 이더넷 컨트롤러 (주소 0x1f00100000)
             │        │   └ PCIe 컨트롤러 (Pi 5의 RP1 칩이 여기에 연결됨)
             │        └ 칩 내부 연결망(AXI)
             └ platform: 자동으로 찾을 수 없어 Device Tree로 알려 주는 장치들
```

부모 아래에 자식이 놓이는 계층이 그대로 보입니다. Pi 5의 이더넷은 별도 칩(RP1) 안에 있고, 그 칩이 PCIe로 본체(SoC)에 연결되어 있어서 경로가 이렇게 깊어집니다. `1f00100000`처럼 장치 이름 앞의 숫자는 그 장치의 레지스터 주소입니다.

#### eth0과 이더넷 장치는 다른 카드다

`readlink -f /sys/class/net/eth0/driver`는 끝이 `.../net/eth0/driver`인 경로를 출력했지만, 이 링크는 실제로 없습니다. `readlink -f`는 마지막 이름이 없어도 그 경로를 만들어 출력하기 때문입니다. `driver` 링크는 `eth0` 쪽이 아니라 그 부모인 이더넷 장치(`1f00100000.ethernet`) 쪽에 있습니다.

- `1f00100000.ethernet`: 하드웨어 장치 카드. 버스(platform)에 속하고 드라이버(macb)가 붙습니다.
- `eth0`: 그 하드웨어를 "네트워크 인터페이스"로 보여 주는 class 쪽 카드. 드라이버가 probe 안에서 만들었고, `device` 링크로 부모 하드웨어를 가리킵니다.

ebchar0은 하드웨어 카드 없이 class 쪽 카드만 있는 경우라고 볼 수 있습니다.

#### /dev와 /sys는 무엇이 다른가

가게에 비유하면 `/dev/ebchar0`은 **출입문**(물건, 즉 데이터를 주고받는 곳)이고, `/sys/class/ebchar/ebchar0/`은 **가게 앞 안내판**(번호, 현재 재고량 같은 상태를 적어 둔 곳)입니다. 출입문으로는 `hello`를 넣고 꺼내고, 안내판에서는 `cat len`으로 "지금 6바이트 있다"를 읽습니다.

| | `/dev/ebchar0` | `/sys/class/ebchar/ebchar0/` |
| --- | --- | --- |
| 정체 | 장치 노드 하나 | 장치 하나에 대응하는 디렉터리 |
| 용도 | 데이터를 주고받는 입구 | 장치의 정보와 설정을 보는 창 |
| 형식 | 바이트 흐름, 형식은 드라이버가 정함 | 파일 하나에 값 하나, 사람이 읽는 텍스트 |
| 접근 | open/read/write/ioctl → `file_operations` | 파일을 읽으면 그 속성의 `show()` 함수 |
| 만드는 쪽 | udev | 커널 |

"현재 데이터 길이" 같은 상태 값 하나를 보여 줄 때는 sysfs가 편합니다. 셸에서 `cat` 한 번으로 볼 수 있고, ioctl처럼 전용 프로그램이 필요 없기 때문입니다. 반대로 많은 데이터를 주고받거나 여러 값을 한 번에 일관되게 바꿔야 하면 `/dev`의 read/write나 ioctl이 맞습니다.

#### sysfs 속성 만드는 법

```c
static ssize_t len_show(struct device *dev, struct device_attribute *attr, char *buf);
static DEVICE_ATTR_RO(len);          /* 이름 len, 읽기 전용(0444), show 함수 len_show */
static struct attribute *ebchar_attrs[] = { &dev_attr_len.attr, NULL };
ATTRIBUTE_GROUPS(ebchar);            /* ebchar_attrs → ebchar_groups */
device_create_with_groups(..., ebchar_groups, "ebchar%d", 0);
```

- `DEVICE_ATTR_RO(len)`은 이름 규칙으로 `len_show` 함수를 찾아 `dev_attr_len`이라는 속성을 만듭니다. 함수 이름을 `len_show`가 아닌 다른 이름으로 지으면 빌드 오류가 납니다.
- show 함수의 `buf`는 커널이 준비한 한 페이지(4KiB 이상) 크기의 버퍼입니다. 사용자 주소가 아니므로 `copy_to_user`가 필요 없고, `sysfs_emit()`으로 텍스트를 씁니다. 반환값은 쓴 바이트 수입니다.
- 속성을 `device_create_with_groups()`에 함께 넘기는 이유: 장치를 먼저 만들고 나중에 속성을 붙이면, 그 사이에 uevent가 나가 udev나 다른 프로그램이 아직 없는 속성 파일을 찾는 경쟁이 생깁니다. 함께 넘기면 uevent가 나가기 전에 파일이 준비됩니다.
- 장치를 지우면(`device_destroy`) 속성 파일도 함께 사라지므로 따로 정리할 코드가 없습니다.

#### 실습: len 속성 읽기

| 확인한 것 | 관찰 | 해석 |
| --- | --- | --- |
| `echo hello \| sudo tee /dev/ebchar0 > /dev/null` 후 `cat .../len` | `6` (`sudo` 없이) | `/dev`로 쓴 데이터 길이를 sysfs에서 텍스트 한 줄로 봅니다. 읽을 때마다 `len_show()`가 불립니다 |
| `ls -l .../len` | `-r--r--r-- ... 16384 ... len` | `DEVICE_ATTR_RO`의 0444 권한이라 누구나 읽을 수 있고 쓸 수는 없습니다 |

`ls -l`의 크기 16384는 실제 내용 길이가 아닙니다. sysfs 파일은 내용을 읽는 순간 만들기 때문에 크기를 미리 알 수 없어, show 함수가 쓸 수 있는 최대 크기인 한 페이지(이 Pi는 16KiB)를 크기로 표시합니다. 실제로 읽히는 것은 `6\n` 2바이트입니다.

## 사용한 명령어

| 명령 | 하는 일 | 되돌리기 |
| --- | --- | --- |
| `readlink -f <경로>` | 링크를 끝까지 따라가 실제 경로를 출력합니다. 마지막 이름이 없어도 경로를 출력하므로, 결과 경로가 실제로 있는지는 따로 봐야 합니다. | — |
| `ls /sys/bus` | 커널이 아는 버스 목록을 봅니다. | — |
| `readlink -f /sys/class/net/eth0/device/driver` | eth0의 하드웨어 장치에 붙은 드라이버를 봅니다. | — |
| `cat /sys/class/ebchar/ebchar0/len` | 드라이버가 노출한 sysfs 속성을 읽습니다. | — |
