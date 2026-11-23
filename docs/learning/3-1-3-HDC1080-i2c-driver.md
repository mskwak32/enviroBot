# Phase 3-1-3 — HDC1080 i2c_driver

## 배운 내용

### i2c_driver — 장치와 짝지어질 때 불리는 코드

![hdc1080.c의 세 진입점과 순서](assets/3-hdc1080-driver.svg)

`struct i2c_driver`는 "어떤 I2C 장치를 맡을 수 있고, 맡게 되면 무엇을 하는가"를 담아 I2C 버스 타입에 등록하는 커널 객체입니다. 3-1-2에서 본 다섯 개념 중 ② 드라이버에 해당합니다. 소스는 `kernel/phase3/hdc1080/hdc1080.c`이고, Pi에서 `make`로 빌드합니다.

| 필드 | 정의 |
| --- | --- |
| `.driver.name` | 드라이버 이름. `/sys/bus/i2c/drivers/<이름>`으로 보임 |
| `.driver.of_match_table` | DT `compatible`과 비교할 문자열 표(`struct of_device_id` 배열). 빈 항목 `{ }`이 표의 끝 |
| `.id_table` | DT 없이 이름으로 만든 장치(예: sysfs `new_device`)와 비교할 표(`struct i2c_device_id` 배열) |
| `.probe` | 버스가 짝을 지었을 때 호출. 0을 돌려주면 bind, 음수 오류를 돌려주면 연결되지 않음 |
| `.remove` | 연결이 풀릴 때 호출. probe에서 만든 것을 정리 |

커널 6.18에서 `probe`는 `int probe(struct i2c_client *client)`로 인자가 하나이고, `remove`는 반환값이 없는 `void`입니다. 예전 예제에는 `probe(client, id)`처럼 인자가 둘이거나 `remove`가 `int`를 돌려주는 형태가 있으므로 커널 버전을 확인하고 따릅니다.

`MODULE_DEVICE_TABLE(of, …)`, `MODULE_DEVICE_TABLE(i2c, …)`은 표의 내용을 모듈 파일의 alias 정보로 내보냅니다. 3-1-2에서 `modinfo -F alias hdc100x`로 본 `of:N*T*Cti,hdc1080`, `i2c:hdc1080`이 이렇게 만들어진 것입니다. 우리 모듈도 같은 alias를 갖게 되지만, `/lib/modules`에 설치하고 `depmod`로 색인하기 전에는 udev가 찾지 못하므로 개발 중에는 `insmod`로 직접 올립니다.

`module_i2c_driver(hdc1080_driver)`는 모듈 init에서 `i2c_add_driver()`, exit에서 `i2c_del_driver()`를 호출하는 코드를 만들어 주는 매크로입니다. 드라이버 등록 말고는 init·exit에서 할 일이 없을 때 씁니다.

#### 요구사항에서 코드 구조가 나온 순서

| 요구사항 | 코드 | 이유 |
| --- | --- | --- |
| `ti,hdc1080` 장치와 짝지어져야 함 | `hdc1080_of_match` | 버스 타입이 이 표와 장치의 `compatible`을 비교 |
| 모듈이 올라오면 등록, 내려가면 해제 | `module_i2c_driver()` | init/exit 반복 코드를 줄임 |
| 정말 HDC1080인지 확인 | probe에서 0xFE·0xFF 읽기 | 손으로 확인한 0x5449/0x1050과 다르면 `-ENODEV`로 거절 |
| ID 읽기의 바이트 순서 | `i2c_smbus_read_word_swapped()` | SMBus word는 리틀 엔디언으로 묶으므로 빅 엔디언 센서 값은 뒤집어 받음(`i2cget`의 `0x4954`) |
| 측정: 트리거 → 대기 → 읽기 | `i2c_smbus_write_byte(0x00)` → `msleep(20)` → `i2c_master_recv(4)` | 3-1-1에서 `i2ctransfer`로 손으로 한 순서 그대로 |
| 물리값 변환 | 밀리 단위 정수 연산 | 커널은 부동소수점을 쓰지 않음 |
| 동시 측정 방지 | `mutex` | 한 측정이 끝나기 전 다른 트리거가 들어오면 센서 상태가 꼬임 |
| 사용자 입구 | misc 장치 `/dev/envirobot_hdc1080` | 아래 "misc 장치" 절 |
| 정리 | `remove()`, `devm_kzalloc()` | 입구는 직접 해제하고, 메모리는 연결이 풀릴 때 자동 해제 |

측정값을 `i2c_smbus_read_word_swapped(client, 0x00)`으로 읽지 않는 이유가 있습니다. 이 함수는 포인터 쓰기와 읽기를 Repeated START로 쉬지 않고 이어서 실행하므로, 센서가 변환하는 동안 읽기를 시도해 NACK을 받습니다. `i2cget`으로 측정값을 읽을 수 없었던 것과 같은 이유입니다.

#### probe의 순서에도 이유가 있다

1. `i2c_check_functionality()`: 이 드라이버가 쓰는 전송 방식(원시 I2C, SMBus 바이트 쓰기, word 읽기·쓰기)을 어댑터가 지원하는지 먼저 확인합니다. `i2cdetect -F 1`로 본 목록과 같은 정보입니다.
2. ID 확인: 다른 칩이 같은 주소에 있거나 배선이 틀렸을 때 엉뚱한 장치를 맡지 않게 합니다.
3. 설정 레지스터를 0x1000(리셋 값)으로 씀: Pi를 재부팅해도 센서 전원은 유지되므로, 이전에 hdc100x 같은 다른 드라이버가 바꾼 설정이 남아 있을 수 있습니다. 측정 동작이 이 값(MODE=1, 14비트)을 전제로 하므로 직접 맞춥니다.
4. `devm_kzalloc()`: `devm_`(device-managed) 함수로 할당한 자원은 장치와 드라이버의 연결이 풀릴 때 커널이 자동으로 해제합니다. probe 중간에 실패해도 그 앞에서 할당한 것이 자동으로 정리되므로 오류 경로가 단순해집니다.
5. `misc_register()`를 **마지막**에: 등록하는 순간 `/dev` 노드가 생기고 사용자 프로그램이 `read()`를 부를 수 있습니다. 그 전에 클라이언트·mutex·장치 데이터가 모두 준비되어 있어야 합니다.

`dev_err_probe(dev, err, …)`는 오류 로그를 장치 이름과 함께 남기고 `err`를 그대로 돌려주는 함수입니다. probe가 실패하면 장치는 드라이버 없이 남고, 버스는 그 드라이버와 다시 짝짓지 않습니다.

#### 이름이 네 개다

| 이름 | 무엇의 이름인가 | 보이는 곳 |
| --- | --- | --- |
| `hdc1080` | 모듈(소스 파일 `hdc1080.c`에서 정해짐) | `lsmod`, `/sys/module/hdc1080` |
| `envirobot-hdc1080` | 드라이버(`.driver.name`) | `/sys/bus/i2c/drivers/envirobot-hdc1080` |
| `1-0040` | 장치(I2C 코어가 버스 번호와 주소로 정함) | `/sys/bus/i2c/devices/1-0040` |
| `envirobot_hdc1080` | `/dev` 장치 노드(`misc.name`) | `/dev/envirobot_hdc1080` |

3-1-2의 다섯 개념이 각각 다른 이름을 갖는다는 것을 이 드라이버에서 직접 확인할 수 있습니다.

#### 실습: insmod 한 번으로 매칭·probe·bind가 일어났다

blacklist로 hdc100x가 빠져 장치 `1-0040`만 남은 상태에서, Pi에서 빌드한 모듈을 직접 올렸습니다.

```
$ modinfo -F alias ./hdc1080.ko
of:N*T*Cti,hdc1080C*                 ← MODULE_DEVICE_TABLE(of, …)가 만든 패턴
of:N*T*Cti,hdc1080
i2c:hdc1080                          ← MODULE_DEVICE_TABLE(i2c, …)가 만든 패턴

$ sudo insmod hdc1080.ko
$ dmesg | tail -2
[ 4280.377525] hdc1080: loading out-of-tree module taints kernel.
[ 4280.379499] envirobot-hdc1080 1-0040: probed, /dev/envirobot_hdc1080
               └ 드라이버 이름 └ 장치 이름   └ probe 끝의 dev_info

$ readlink /sys/bus/i2c/devices/1-0040/driver
../../../../../../../bus/i2c/drivers/envirobot-hdc1080
$ i2cdetect -y -r 1 0x40 0x40
40: UU                                ← 이제 우리 드라이버가 사용 중

$ sudo rmmod hdc1080
$ dmesg | tail -1
[ 4572.759916] envirobot-hdc1080 1-0040: removed
$ ls /dev/envirobot_hdc1080
ls: '/dev/envirobot_hdc1080'에 접근할 수 없음: 그런 파일이나 디렉터리가 없습니다
$ readlink /sys/bus/i2c/devices/1-0040/driver; echo "종료 코드: $?"
종료 코드: 1
```

| 확인한 것 | 관찰 | 해석 |
| --- | --- | --- |
| alias | hdc100x와 같은 `ti,hdc1080` 패턴 | 표 두 개가 모듈의 alias 정보로 들어감. 설치하면 udev 자동 로드 대상이 됨 |
| taint 메시지 | `loading out-of-tree module taints kernel` | 커널 소스 밖에서 빌드한 모듈이라는 표시(1-Linux-커널-기초). 동작에는 영향 없음 |
| probe | `envirobot-hdc1080 1-0040: probed` | `i2c_add_driver()` → 버스 match → probe가 ID 확인·설정 쓰기·misc 등록까지 성공 |
| bind | `driver` → `drivers/envirobot-hdc1080`, `UU` | 3-1-2에서 hdc100x가 차지하던 자리에 우리 드라이버가 들어감 |
| remove | `removed`, `/dev` 노드 사라짐, `driver` 링크 없음 | `rmmod` → exit → `i2c_del_driver()` → remove → `misc_deregister()`. 장치 `1-0040`은 남아 처음 상태로 돌아감 |

#### 헷갈리는 점: 함수가 전부 static인데 커널은 어떻게 부르나

C에서 함수나 전역 변수 앞의 `static`은 **이름의 연결 범위(linkage)** 를 그 소스 파일 안으로 제한합니다. 다른 `.c` 파일이 `hdc1080_probe`라는 **이름으로** 이 함수를 찾아 부를 수 없다는 뜻입니다. 함수가 메모리 어디에 있든 **주소(함수 포인터)를 받은 쪽은 부를 수 있다**는 점은 그대로입니다. `static`이 막는 것은 이름으로 찾는 것이지, 주소로 호출하는 것이 아닙니다.

```
hdc1080.c (이 파일 안에서만 이름이 보임)
  static int hdc1080_probe(...)        ─┐
  static void hdc1080_remove(...)       ├ 주소를 구조체에 담음
  static struct i2c_driver hdc1080_driver = { .probe = hdc1080_probe, .remove = ... }
          │
          └ module_i2c_driver → init에서 i2c_add_driver(&hdc1080_driver)  ← 구조체 주소를 버스에 넘김
                                         │
I2C 버스 코어 (다른 파일)                  └ 나중에 driver->probe(client)로 포인터를 통해 호출
```

`file_operations`의 `.read`, misc의 `.fops`도 같습니다. 커널이 드라이버 함수를 부르는 길은 거의 모두 "구조체에 담긴 함수 포인터"이므로, 이름을 밖에 공개할 필요가 없습니다. 그래서 커널 드라이버는 다음 이유로 대부분을 `static`으로 둡니다.

- 같은 드라이버가 커널 설정에 따라 내장(built-in)될 수도 있습니다. 내장되면 수천 개 드라이버가 하나의 실행 파일(`vmlinux`)로 링크되므로, `static`이 아닌 같은 이름이 둘 있으면 링크 오류가 납니다. `static`이면 이름이 파일 안에 갇혀 겹쳐도 문제가 없습니다.
- 다른 모듈이 실제로 써야 하는 함수만 `EXPORT_SYMBOL()`로 명시적으로 공개하는 것이 커널의 관례입니다. 공개하지 않을 것은 `static`으로 숨겨 실수로 의존하지 않게 합니다.
- 모듈의 init·exit 함수도 `static`입니다. 커널은 이름이 아니라 `module_init()`·`module_exit()` 매크로가 특별한 위치에 기록해 둔 주소로 찾습니다. `module_i2c_driver()`가 만들어 주는 init·exit도 같습니다.

### misc 장치 — /dev 입구를 한 번에 등록한다

misc(miscellaneous) 장치는 major 번호 10을 여러 드라이버가 나눠 쓰고, 각자 minor 번호 하나를 받는 문자 장치 등록 방식입니다(2-1의 major·minor 그림에서 `10 misc`). Phase 2의 ebchar는 `alloc_chrdev_region()` → `cdev_add()` → `class_create()`·`device_create()` 세 단계로 장치 번호 할당, 함수 표 연결, `/dev` 노드 생성을 했습니다. `misc_register()`는 이 셋을 한 번에 합니다. 장치가 하나뿐인 드라이버에 흔히 씁니다.

| `struct miscdevice` 필드 | 뜻 |
| --- | --- |
| `minor = MISC_DYNAMIC_MINOR` | minor 번호를 커널이 비어 있는 것으로 골라 줌 |
| `name` | `/dev` 아래 노드 이름 |
| `fops` | 이 노드를 열었을 때 쓸 `file_operations` |
| `parent` | 부모 장치. sysfs에서 이 misc 장치가 `1-0040` 아래에 놓여, 어느 하드웨어의 입구인지 드러남 |

#### open이 우리 함수 표에 도달하는 순서

![misc 장치에서 open이 드라이버 함수 표에 도달하는 순서](assets/3-misc-device.svg)

misc 코어(`drivers/char/misc.c`)는 부팅 때 major 10 전체를 문자 장치로 **한 번** 등록해 두고, 등록된 misc 장치들의 목록(minor, 이름, `fops`)을 관리합니다. 개별 드라이버는 major를 직접 등록하지 않고 이 목록에 한 줄을 추가할 뿐입니다.

1. 프로그램이 `/dev/envirobot_hdc1080`을 엽니다. 이 노드에는 `c 10:N`(문자 장치, major 10, minor N)만 적혀 있습니다(2-1의 장치 노드).
2. VFS가 major 10으로 문자 장치 표를 찾으면, 그 자리에는 misc 코어의 `open` 함수가 등록되어 있습니다.
3. misc 코어의 `misc_open()`이 minor N으로 목록을 검색해 우리 `struct miscdevice`를 찾습니다.
4. 그 장치의 `fops`(`hdc1080_fops`)로 이 열린 파일의 함수 표를 바꾸고, `file->private_data`에 miscdevice 주소를 넣습니다. 우리 `fops`에 `.open`이 있으면 이어서 그것을 부릅니다(이 드라이버에는 없음).
5. 이후 같은 파일에 대한 `read()`는 misc 코어를 거치지 않고 바로 `hdc1080_read()`로 갑니다.

Phase 2의 ebchar는 자기 major를 직접 받아 2번 단계에 자기 `file_operations`가 바로 등록되어 있었습니다. misc는 2번에 공용 접수 창구(misc 코어)가 있고 3·4번에서 minor로 실제 드라이버에 넘긴다는 점이 다릅니다. 등록된 misc 장치 목록은 `/proc/misc`에서, 각 장치는 `/sys/class/misc/`에서 볼 수 있습니다.

#### 실습: /dev 노드와 sysfs 위치

```
$ ls -l /dev/envirobot_hdc1080
crw------- 1 root root 10, 264 11월 23일  17:54 /dev/envirobot_hdc1080
│                      └┬─┘└┬┘
│                       │   └ minor: misc 코어가 비어 있는 번호를 골라 줌
│                       └ major 10: misc
└ c = 문자 장치, rw------- = root만 읽기·쓰기

$ readlink -f /sys/class/misc/envirobot_hdc1080
/sys/devices/platform/axi/1000120000.pcie/1f00074000.i2c/i2c-1/1-0040/misc/envirobot_hdc1080
                                                               └ misc.parent = 1-0040
```

`misc.parent`를 지정했기 때문에 misc 장치가 센서 장치 `1-0040` 아래에 놓였습니다. 경로만 보고도 이 `/dev` 노드가 i2c-1 버스 0x40 장치의 입구라는 것을 알 수 있습니다. 노드 권한이 root 전용이라 시험 프로그램은 `sudo`로 실행했습니다.

#### container_of — 멤버 주소로 바깥 구조체를 찾는다

misc 코어는 노드가 열릴 때 `file->private_data`에 `struct miscdevice`의 주소를 넣어 둡니다. 그런데 `read()`에서 필요한 것은 그 miscdevice를 **멤버로 품고 있는** 우리 구조체 `struct hdc1080`입니다(I2C 클라이언트와 mutex가 거기 있음).

```
struct hdc1080 (메모리)
┌──────────────────────┐ ← 찾고 싶은 주소 = misc 주소 − offsetof(struct hdc1080, misc)
│ client               │
├──────────────────────┤ ← private_data가 가리키는 곳 (misc 멤버의 주소)
│ misc                 │
├──────────────────────┤
│ lock                 │
└──────────────────────┘
```

`container_of(ptr, type, member)`는 "ptr이 type 구조체의 member를 가리킨다면, 그 구조체의 시작 주소는 ptr에서 member의 위치(offset)를 뺀 곳"이라는 계산을 해 주는 매크로입니다. 커널은 이 방식으로 범용 객체(miscdevice, cdev, device 등)를 드라이버 고유 구조체 안에 넣고, 콜백에서 바깥 구조체를 되찾습니다. 전역 변수를 쓰지 않으므로 같은 드라이버가 장치 여러 개를 맡아도 장치마다 데이터가 분리됩니다.

### read() 계약 — 측정 한 번을 한 묶음으로

드라이버와 사용자 프로그램은 `kernel/phase3/hdc1080/envirobot_hdc1080.h`를 함께 include해 형식을 맞춥니다. 이렇게 커널과 사용자 공간이 주고받는 데이터 형식을 ABI(Application Binary Interface: 컴파일된 프로그램끼리 바이트 수준에서 지키는 약속)라고 하며, 한번 정하면 양쪽이 같이 바뀌지 않는 한 바꿀 수 없습니다.

| 위치(바이트) | 필드 | 타입 | 뜻 |
| --- | --- | --- | --- |
| 0~3 | `temp_mc` | `__s32` | 온도, 밀리 ℃. 영하가 있으므로 부호 있음 |
| 4~7 | `humidity_mpct` | `__u32` | 상대습도, 밀리 %RH |
| 8~15 | `timestamp_ns` | `__u64` | 측정값을 받은 시각, `CLOCK_BOOTTIME` 기준 나노초 |

- `__s32`, `__u64` 같은 고정 크기 타입은 32비트·64비트 프로그램 어디서나 크기가 같습니다. `long`처럼 환경마다 크기가 다른 타입을 쓰면 배치가 어긋납니다(아래 절).
- 8바이트 필드를 8의 배수 위치에 두어 컴파일러가 중간에 빈 칸(padding)을 넣지 않게 했습니다. 빈 칸이 있으면 초기화되지 않은 커널 메모리가 사용자에게 새어 나갈 수 있고, 32·64비트 간 배치가 달라질 수 있습니다.
- `CLOCK_BOOTTIME`은 부팅 후 흐른 시간으로, 절전 중에도 멈추지 않습니다. Android의 `SystemClock.elapsedRealtimeNanos()`와 같은 기준이라 Phase 5의 HAL·Framework에서 그대로 쓸 수 있습니다. 벽시계 시각(`CLOCK_REALTIME`)은 사용자가 시간을 바꾸면 뒤로 갈 수 있어 측정 순서를 판단하는 데 부적합합니다.

| 상황 | `read()` 결과 |
| --- | --- |
| 정상 | 16(구조체 크기)을 돌려주고 버퍼에 측정값 하나 |
| 버퍼가 16바이트보다 작음 | `-EINVAL`. 값이 잘린 채 전달되는 것을 막음 |
| I2C 통신 실패 | I2C 계층의 오류(`-EIO`, `-ENXIO` 등) 그대로. 잘못된 숫자를 값처럼 보내지 않음 |
| 측정을 기다리는 중 시그널 | `-ERESTARTSYS`(mutex 대기 중단) |

read가 0(파일 끝)을 돌려주는 경우가 없으므로 `cat /dev/envirobot_hdc1080`은 멈추지 않고 계속 측정합니다. 2-2의 ebchar가 EOF로 0을 돌려줬던 것과 다른 계약입니다. 그래서 시험 프로그램 `test/hdc1080_test.c`로 원하는 횟수만큼 읽습니다.

#### __s32, __u32, __u64 — 커널과 사용자 공간이 함께 쓰는 고정 크기 정수

이름의 규칙은 `s` = signed(부호 있음), `u` = unsigned(부호 없음), 숫자 = 비트 수입니다. 커널 헤더 `<linux/types.h>`(실제 정의는 `asm-generic/int-ll64.h`)가 다음처럼 정의합니다.

| 타입 | 크기 | 값의 범위 | C 표준의 같은 뜻 | 커널 내부용 이름 |
| --- | --- | --- | --- | --- |
| `__s32` | 4바이트 | −2,147,483,648 ~ 2,147,483,647 | `int32_t` | `s32` |
| `__u32` | 4바이트 | 0 ~ 4,294,967,295 | `uint32_t` | `u32` |
| `__u64` | 8바이트 | 0 ~ 약 1.8 × 10^19 | `uint64_t` | `u64` |

필요한 이유는 두 가지입니다.

- **크기 고정:** C의 `int`, `long`은 크기가 컴파일 환경에 따라 다릅니다. 예를 들어 `long`은 64비트 Linux 프로그램에서 8바이트, 32비트 프로그램에서 4바이트입니다. Pi의 커널은 64비트이지만 Android에는 32비트 프로그램도 있을 수 있어, `long`을 쓰면 같은 16바이트를 서로 다르게 해석합니다.
- **양쪽에서 쓸 수 있는 이름:** `int32_t` 같은 C 표준 이름은 C 라이브러리(libc)의 `<stdint.h>`가 정의합니다. 커널은 libc 없이 빌드되므로 사용자 공간과 공유하는 헤더(uapi 헤더)가 `<stdint.h>`에 의존할 수 없습니다. 그래서 커널이 직접 정의한 이름을 씁니다. 앞의 `__`(밑줄 두 개)는 C 규격상 시스템용으로 예약된 이름 공간이라, 사용자 프로그램이 따로 만든 `u32` 같은 이름과 충돌하지 않습니다.

그래서 관례는 다음과 같습니다. 커널과 사용자 공간이 **함께 보는 헤더**(`envirobot_hdc1080.h`, 2-2의 `ebchar_ioctl.h`)에는 `__s32`·`__u32`·`__u64`를 쓰고, 커널 **내부 코드**(`hdc1080.c` 안의 `u8 buf[4]`, `u16 raw_t`)에는 밑줄 없는 `u8`·`u16`·`s32`를 씁니다. 사용자 프로그램은 `<linux/types.h>`를 include하면 같은 `__u32`를 쓸 수 있습니다.

#### 정수로 변환하는 방법

3-1-1의 변환식을 밀리 단위로 바꾸면 다음과 같습니다.

```
temp_mc       = (raw_t × 165000) >> 16 − 40000
humidity_mpct = (raw_h × 100000) >> 16
```

- `>> 16`은 2^16 = 65536으로 나누는 것과 같은 비트 이동이고, 나머지는 버립니다.
- `raw × 165000`의 최댓값은 65535 × 165000 = 10,813,275,000으로, 32비트 부호 없는 정수의 최댓값 4,294,967,295를 넘습니다. 그래서 `(u64)`로 바꾼 뒤 곱합니다. 32비트로 곱하면 값이 넘쳐 엉뚱한 온도가 나옵니다.
- 3-1-1의 측정값으로 확인하면 26796 × 165000 = 4,421,340,000, `>> 16` = 67464, − 40000 = **27464 m℃**(27.464 ℃)입니다. 손 계산 27.46 ℃와 같습니다.

#### 실습: 시험 프로그램으로 계약과 측정값을 확인했다

`test/hdc1080_test.c`를 Pi에서 `gcc`로 빌드해 1초 간격으로 세 번 측정했습니다.

```
$ sudo ./hdc1080_test 3
[ OK ] 4바이트 read 거부 (Invalid argument)
temp=  26.094 C  rh= 58.117 %  t=4548.072505342 s
temp=  26.255 C  rh= 58.087 %  t=4549.096504790 s
temp=  26.296 C  rh= 58.087 %  t=4550.120502690 s
```

| 확인한 것 | 관찰 | 해석 |
| --- | --- | --- |
| 작은 버퍼 | 4바이트 `read()`가 `EINVAL` | 구조체 단위로만 준다는 계약대로 동작 |
| 측정값 | 26.1~26.3 ℃, 58.1 %RH | 3-1-1에서 손으로 변환한 값과 같은 범위. 기준 계측이 없어 정확도는 확인하지 못함 |
| 측정 시각 | 매번 증가, 간격 약 1.024 s | `sleep(1)` 1초에 측정 대기 `msleep(20)`과 I2C 전송·호출 시간이 더해짐. 같은 값을 다시 준 것이 아니라 매번 새로 측정함 |
| 시각 기준 | 약 4548 s | `CLOCK_BOOTTIME` = 부팅 후 경과 시간. `dmesg`의 `[ 4280.37…]`(부팅 후 초)과 같은 기준이라 서로 비교할 수 있음 |

## 결정과 주의점

- 사용자 입구는 misc 문자 장치 + 고정 구조체 `read()`로 정했습니다. 비교한 선택지는 다음과 같습니다.
  - misc 문자 장치(선택): 온도·습도·시각이 같은 측정에서 나온 한 묶음으로 전달되고, Phase 2의 `file_operations` 지식을 이어 쓰며, Phase 5 HAL이 `/dev` 노드를 여는 구조와 바로 이어집니다. 구조체 ABI를 직접 정의하고 지켜야 합니다.
  - sysfs 속성: 가장 간단하지만 온도와 습도가 다른 파일이라 측정 시점이 달라지고 측정 시각을 함께 주기 어렵습니다.
  - hwmon: 표준 이름(`temp1_input` 등)과 도구 지원이 있지만 sysfs와 같은 동시성 문제가 있습니다.
  - IIO: 센서용 표준이고 타임스탬프를 지원하지만 첫 드라이버로는 구조가 큽니다.
- misc 이름 `envirobot_hdc1080`이 고정이므로 이 드라이버는 센서 하나만 지원합니다.
- 파일이 열린 상태에서 sysfs `unbind`로 연결을 풀면, remove 뒤 `devm`이 장치 데이터를 해제한 다음에도 열린 파일의 `read()`가 그 데이터를 쓸 수 있습니다. 학습용 드라이버라 이 경우는 다루지 않았습니다. `rmmod`는 `.owner = THIS_MODULE` 덕분에 파일이 열려 있는 동안 거부됩니다(2-1의 모듈 사용 횟수).

## 사용한 명령어

| 명령 | 하는 일 | 되돌리기 |
| --- | --- | --- |
| `make` (`kernel/phase3/hdc1080/`) | 실행 중인 커널의 빌드 시스템으로 `hdc1080.ko` 빌드 | `make clean` |
| `modinfo -F alias ./hdc1080.ko` | 빌드한 모듈의 alias 패턴 확인. `./`를 붙여 설치된 모듈이 아닌 이 파일을 지정 | — |
| `sudo insmod hdc1080.ko` | 모듈 로드. init이 드라이버를 등록하고 버스 match로 probe가 호출됨 | `sudo rmmod hdc1080` |
| `readlink -f /sys/class/misc/envirobot_hdc1080` | misc 장치의 실제 sysfs 위치(부모 장치 포함) 확인 | — |
| `gcc -Wall -Wextra -o hdc1080_test hdc1080_test.c` (`test/`) | 시험 프로그램 빌드 | `rm hdc1080_test` |
| `sudo ./hdc1080_test 3` | 작은 버퍼 거부 확인 후 1초 간격으로 3회 측정 | — |
| `sudo rmmod hdc1080` | 모듈 제거. exit → 드라이버 해제 → remove 호출 | `sudo insmod hdc1080.ko` |
