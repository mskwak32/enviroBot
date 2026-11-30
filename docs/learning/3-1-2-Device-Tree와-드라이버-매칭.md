# Phase 3-1-2 — Device Tree와 드라이버 매칭

## 배운 내용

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

#### 헷갈리는 점: "장치"는 세 층이고, platform 장치는 가운데 층이다

![장치라는 말의 세 층](assets/3-device-layers.svg)

"장치"라는 말은 세 가지를 가리킵니다. 하드웨어 쪽 장치와 사용자 영역에서 여는 장치 사이에, 커널이 만든 장치 객체가 하나 더 있습니다.

| 층 | 정의 | HDC1080의 예 | 생기는 조건 |
| --- | --- | --- | --- |
| ① 물리 하드웨어 | 보드 위의 실제 부품·회로 | HDC1080 칩 | 배선 |
| ② 커널 장치 객체 | 커널이 하드웨어 하나를 나타내려고 메모리에 만든 구조체. 공통 부분 `struct device`를 품고 있음 | `i2c_client` `1-0040` | DT 노드 등 기술 정보. 드라이버가 없어도 존재 |
| ③ `/dev` 장치 노드 | 사용자 프로그램이 `open()`하는 입구 파일 | `/dev/envirobot_hdc1080` | 묶인 드라이버가 만들어야 생김 |

platform 장치(`struct platform_device`)는 새로운 네 번째 개념이 아니라 **②의 한 종류**입니다. I2C 버스에 붙은 장치 객체가 `i2c_client`이듯, platform 버스에 붙은 장치 객체가 `platform_device`입니다.

```c
struct i2c_client {                 struct platform_device {
    unsigned short addr;  /* 0x40 */    const char *name;
    struct i2c_adapter *adapter;        struct device dev;      /* 공통 부분 */
    struct device dev;    /* 공통 부분 */  u32 num_resources;
    ...                                 struct resource *resource; /* reg, IRQ */
};                                      ...
                                    };
```

두 구조체는 모두 `struct device`를 멤버로 품고, 버스에 따라 다른 정보를 덧붙입니다. I2C는 버스 주소와 어댑터를, platform은 레지스터 주소·IRQ 같은 자원 목록을 붙입니다. 디바이스 모델(sysfs 디렉터리, parent, `driver` 링크, devm 자원, uevent)이 다루는 것은 공통 부분인 `struct device`입니다. 그래서 두 종류 모두 `/sys/bus/<버스>/devices/` 아래에 보이고 `driver` 링크를 가집니다. 커널 코드는 3-1-3의 `container_of`와 같은 방법으로 `struct device`에서 바깥 구조체를 되찾습니다.

지금 보드에도 platform 장치가 이미 있습니다. HDC1080 장치의 sysfs 경로 `/sys/devices/platform/axi/1000120000.pcie/1f00074000.i2c/i2c-1/1-0040`에서 `1f00074000.i2c`가 RP1의 I2C 컨트롤러를 나타내는 platform 장치이고, 여기에 `i2c_designware` 드라이버가 묶여 버스 `i2c-1`을 만들었습니다. 즉 platform 장치(컨트롤러) 아래에 I2C 버스가 생기고, 그 아래에 I2C 장치(센서)가 붙는 부모·자식 관계입니다.

②와 ③도 일대일이 아닙니다. 장치 객체 하나에 `/dev` 입구가 없을 수도(I2C 컨트롤러 자체), 다른 드라이버가 만든 입구가 있을 수도(`i2c-dev`가 버스마다 만든 `/dev/i2c-1`) 있습니다. ③은 드라이버가 필요할 때 만드는 선택 사항입니다.

#### 헷갈리는 점: "장치"와 "노드"가 붙는 이름 전체 비교

![HDC1080, PCA9685, 버튼이 DT 노드에서 /dev 노드까지 각 층에서 갖는 이름](assets/3-device-names.svg)

3.3까지 진행하면서 "장치"가 붙는 이름이 늘었습니다. 위의 세 층 중 ② 커널 장치 객체가 다시 두 종류로 나뉘고, DT 노드와 sysfs 디렉터리까지 함께 놓으면 다음과 같습니다. 그림의 번호는 표의 번호와 같습니다.

| | 정의 | 장치인가 | 존재하는 곳 | 보드의 예 |
| --- | --- | --- | --- | --- |
| 물리 장치 | 보드 위의 실제 칩 | 장치(하드웨어) | 보드 | HDC1080 칩, PCA9685 칩, 택트 스위치 |
| ① DT 노드 | "어느 버스 어느 주소에 무엇이 있다"를 적은 기술 데이터 | 아님. 장치를 만들라는 기록 | 펌웨어가 넘긴 DT, `/sys/firmware/devicetree/base` | `hdc1080@40`, `pwm@41`, `envirobot-button` |
| ② 버스 장치 | DT 노드를 읽고 커널이 만든 장치 객체. 버스에 붙어 드라이버와 짝지어지는 대상. I2C 버스면 `i2c_client`, platform 버스면 `platform_device` | 장치(커널 객체) | 커널 메모리, `/sys/bus/<버스>/devices/` | I2C `1-0040`, I2C `1-0041`, platform `envirobot-button` |
| ③ class 장치 | probe에 성공한 드라이버가 "이 장치로 할 수 있는 기능"을 보여 주려고 추가로 등록한 장치 객체. 부모가 ②이고, 기능 종류(class)별로 모아 보인다 | 장치(커널 객체, 논리적) | 커널 메모리, `/sys/class/<종류>/` | misc `envirobot_hdc1080`, pwm `pwmchip1`, misc `envirobot_button` |
| ④ `/dev` 장치 노드 | 사용자 프로그램이 `open()`·`read()`하는 특수 파일. major:minor 번호로 드라이버의 파일 연산과 이어진다 | 파일(입구) | `/dev` | `/dev/envirobot_hdc1080`, `/dev/envirobot_button`. PCA9685는 없음 |
| sysfs 장치 디렉터리 | ②·③ 객체를 파일 형태로 보여 주는 디렉터리 | 아님. 객체를 보여 주는 창 | `/sys/devices/…` (다른 경로는 이곳으로 가는 링크) | `/sys/bus/i2c/devices/1-0041`, `/sys/class/pwm/pwmchip1` |

그림의 세 열을 위에서 아래로 따라 읽습니다.

1. ① DT 노드는 기록일 뿐이고, 커널이 이것을 읽어 ② 버스 장치를 만듭니다. HDC1080·PCA9685는 I2C 컨트롤러 노드 아래에 있어 I2C 장치가 되고, 버튼은 루트 아래에 있어 platform 장치가 됩니다(3-1-4).
2. 버스가 ②와 드라이버를 짝지어 probe를 호출합니다.
3. probe에서 드라이버가 ③ class 장치를 등록합니다. HDC1080·버튼 드라이버는 misc 장치(번호 하나로 간단히 문자 장치를 만드는 틀, 3-1-3)를, `pwm-pca9685`는 PWM 코어를 거쳐 `pwmchip1`을 등록했습니다.
4. ③에 major:minor 번호가 있으면 udev가 ④ `/dev` 노드를 만듭니다. misc 장치는 번호가 있어 `/dev` 노드가 생기지만, PWM 코어는 번호를 주지 않아 `pwmchip1`에는 `/dev` 노드가 없습니다. 대신 sysfs 파일(`export`, `period` 등)로 쓸 수 있게 열어 둡니다.

"노드"도 두 뜻으로 쓰입니다. ① DT 노드는 Device Tree 안의 한 항목(기록)이고, ④ 장치 노드는 `/dev` 아래의 파일입니다. 이름만 비슷하고 서로 다른 것입니다. 마찬가지로 sysfs의 디렉터리는 장치 그 자체가 아니라 커널 메모리에 있는 장치 객체를 보여 주는 창입니다. `/sys/bus/i2c/devices/1-0041`과 `/sys/class/pwm/pwmchip1`은 모두 `/sys/devices/…` 아래 실제 디렉터리로 가는 링크이고, `readlink -f`로 따라가면 `pwmchip1`이 `1-0041`의 하위 디렉터리에 있는 것이 보입니다.

`hdc1080@40(DT 노드) → 1-0040(I2C 장치) → probe → envirobot_hdc1080(misc class 장치) → /dev/envirobot_hdc1080(장치 노드)`

`pwm@41(DT 노드) → 1-0041(I2C 장치) → probe → pwmchip1(pwm class 장치) → /dev 노드 없음, sysfs 파일로 제어`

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

- 커널에는 이미 HDC1080용 드라이버 `hdc100x`가 모듈(`CONFIG_HDC100X=m`)로 들어 있고, alias에 `of:N*T*Cti,hdc1080`이 있어 DT 노드가 생기면 자동 로드됩니다. 우리 드라이버와 겹치지 않게 하는 방법으로 다음 셋을 비교해 **blacklist**를 골랐습니다.
  - blacklist(선택): DT는 표준 바인딩 `ti,hdc1080`을 그대로 쓰고, `/etc/modprobe.d/`의 설정 한 줄로 hdc100x 자동 로드만 막습니다. 파일을 지우면 원래대로 돌아가고, AOSP로 옮길 때는 커널 설정에서 `CONFIG_HDC100X`를 빼는 것으로 같은 결정을 반영할 수 있습니다.
  - 자체 compatible(`envirobot,hdc1080` 등): 시스템 설정은 바꾸지 않지만, 공식 바인딩이 아닌 임의 제조사 접두사를 쓰게 됩니다.
  - 기존 hdc100x 사용: 바로 동작하지만, 직접 `i2c_driver`를 구현한다는 3.1 목표와 맞지 않습니다.
- overlay는 라벨 `i2c_arm`을 대상으로 합니다. Pi 기본 DT가 모델과 관계없이 헤더 I2C 버스에 붙여 두는 라벨이라, 노드 경로(`axi/pcie@…/rp1/i2c@74000`)를 직접 적지 않아도 됩니다.

## 사용한 명령어

| 명령 | 하는 일 | 되돌리기 |
| --- | --- | --- |
| `N=$(readlink -f /sys/bus/i2c/devices/i2c-1/of_node)` | i2c-1 버스를 만든 DT 노드의 실제 경로를 변수 `N`에 저장. `readlink -f`는 링크를 끝까지 따라감 | — |
| `tr '\0' '\n' < $N/compatible` | DT 문자열 속성의 NUL 구분자를 줄바꿈으로 바꿔 출력 | — |
| `modinfo -F alias hdc100x` | 모듈이 자동 로드될 때 비교되는 alias 패턴만 출력 | — |
| `dtc -@ -I dts -O dtb -o envirobot-hdc1080.dtbo envirobot-hdc1080-overlay.dts` | overlay 소스를 이진 `.dtbo`로 컴파일. `-@`는 라벨 정보 포함 | — (파일 생성) |
| `echo 'dtoverlay=envirobot-hdc1080' \| sudo tee -a /boot/firmware/config.txt` | 부팅 설정 끝(`[all]` 구역)에 overlay 적용 줄 추가. `tee -a`는 파일 끝에 덧붙임 | 백업한 `config.txt`로 복원, `/boot/firmware/overlays/envirobot-hdc1080.dtbo` 삭제 후 재부팅 |
| `echo 'blacklist hdc100x' \| sudo tee /etc/modprobe.d/envirobot-blacklist-hdc100x.conf` | hdc100x의 alias 기반 자동 로드를 막는 modprobe 설정 생성 | 그 파일 삭제 후 재부팅 |
| `i2cdetect -y -r 1 0x40 0x40` | 0x40 한 주소를 1바이트 읽기 방식(`-r`)으로 검사 | — |
