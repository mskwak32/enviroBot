# Phase 2-3 — sysfs와 디바이스 모델

## 배운 내용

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

#### /dev와 /sys는 무엇이 다른가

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
