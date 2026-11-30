# 07. Device Tree와 드라이버 매칭

06장에서 버스가 장치와 드라이버를 짝짓는다고 했는데, 그 전에 커널이 "어디에 어떤 장치가 있는지"를 알아야 장치 객체를 만들 수 있습니다. USB 장치는 꽂으면 스스로 정체를 알리지만, I2C 센서나 GPIO 버튼은 그런 기능이 없습니다. 이 장에서는 이런 하드웨어를 커널에 알려 주는 Device Tree를 익히고, 보드에 HDC1080을 기술하는 overlay를 직접 만들어 넣어 장치가 생기고 드라이버와 짝지어지는 과정을 따라갑니다. 그 과정에서 커널에 이미 있던 드라이버가 먼저 장치를 차지한 문제도 만나고 해결합니다.

1. Device Tree는 스스로 알리지 못하는 하드웨어를 커널에 알려 주는 데이터다.
2. DT 노드 하나가 장치가 되고, 모듈이 자동으로 로드되고, probe까지 가는 순서
3. overlay로 기본 DT를 고치지 않고 노드를 덧붙인다.
4. 같은 장치를 노리는 드라이버가 둘이면 먼저 붙은 쪽이 차지한다.

| 용어 | 한 줄 정의 | 비유 |
| --- | --- | --- |
| Device Tree(DT) | 보드에 어떤 하드웨어가 어느 버스, 어느 주소에 있는지를 나무 구조로 적은 데이터 | 건물 배치도 |
| DT 노드 | 장치나 버스 하나를 나타내는 DT의 항목 | 배치도의 방 하나 |
| `compatible` | 노드가 어떤 하드웨어와 호환되는지 `"제조사,모델"`로 적은 속성. 드라이버를 찾는 열쇠 | 방 문패 |
| overlay | 기본 DT 위에 덧붙이는 DT 조각 | 배치도 위에 덧대는 투명지 |
| MODALIAS | 장치를 맡을 모듈을 찾는 검색 문자열 | 구인 공고의 자격 조건 |
| alias | 모듈이 "나는 이런 장치를 맡는다"고 적어 둔 패턴 | 구직자의 이력서 |

## Device Tree

![DT 소스가 병합되고 장치가 생겨 probe까지 가는 다섯 단계](assets/3-dt-to-probe.svg)

USB·PCIe 장치는 연결되면 제조사·제품 ID를 스스로 알려 주고, 커널은 그것으로 장치를 찾아냅니다(열거, enumeration). I2C 장치에는 이런 기능이 없습니다. 마스터가 주소를 불러야만 응답할 뿐이라(10장), 커널은 i2c-1의 0x40에 무엇이 있는지 스스로 알 수 없습니다. GPIO 핀에 연결한 버튼도 마찬가지입니다.

Device Tree(DT)는 이런 하드웨어가 어느 버스, 어느 주소에 있는지를 나무 구조로 적은 하드웨어 기술 데이터입니다. 실행되는 코드가 아니라, 커널이 부팅할 때 읽어 장치 객체를 만들고 드라이버와 매칭하는 데 쓰는 데이터입니다. DT가 없던 시절에는 보드마다 커널 C 코드에 장치 목록을 적었기 때문에, 보드가 바뀔 때마다 커널을 고쳐야 했습니다.

### 구성 요소

| 요소 | 정의 |
| --- | --- |
| 노드(node) | 장치나 버스 하나를 나타내는 항목. `이름@단위주소` 형식. I2C 버스 노드의 자식 노드가 그 버스 위의 장치다 |
| 속성(property) | 노드 안의 `이름 = 값`. 값은 문자열, 32비트 정수 배열(`< >`), 바이트 배열 등 |
| `compatible` | 어떤 하드웨어와 호환되는지를 `"제조사,모델"`로 적은 문자열 목록. 커널이 드라이버의 `of_match_table`과 비교하는 매칭 열쇠 |
| `reg` | 부모 버스 기준의 주소. I2C 장치에서는 7비트 주소, 메모리 매핑 장치에서는 레지스터 주소와 크기 |
| `status` | `"okay"`면 사용, `"disabled"`면 무시. `config.txt`의 `dtparam=i2c_arm=on`이 바꾼 것이 i2c 노드의 이 값이다 |
| `#address-cells`, `#size-cells` | 자식 노드의 `reg`를 32비트 칸 몇 개(주소 칸, 크기 칸)로 읽을지 정하는 부모 쪽 규칙. I2C 버스는 `<1>`, `<0>` |
| 라벨, `&라벨` | `i2c_arm:`처럼 노드에 붙인 이름과, 그 노드를 가리키는 참조. 경로를 몰라도 기존 노드를 지정할 수 있다 |
| `phandle` | 다른 노드가 이 노드를 숫자로 가리킬 때 쓰는 번호. `&라벨`은 컴파일되면 phandle 값이 된다 |

파일은 세 형식이 있습니다. 사람이 쓰는 소스 `.dts`, `dtc`(Device Tree Compiler)가 컴파일한 이진 파일 `.dtb`, 기존 `.dtb` 위에 덧붙이는 조각 `.dtbo`(overlay)입니다. Pi 펌웨어는 부팅 때 보드 전체를 기술한 기본 `.dtb`에 `/boot/firmware/config.txt`의 `dtoverlay=`로 지정된 `.dtbo`와 `dtparam=` 값을 병합해 커널에 넘깁니다. 그래서 기본 `.dtb`를 건드리지 않고 내 장치 노드만 담은 overlay를 따로 만들 수 있습니다.

### 노드 하나가 probe까지 가는 순서

그림의 번호를 따라 HDC1080 노드가 드라이버의 probe까지 가는 순서입니다.

1. ① 사람이 overlay 소스 `.dts`를 쓰고 `dtc`로 `.dtbo`를 만들어 `config.txt`에 적습니다.
2. ② 부팅 때 펌웨어가 기본 DT와 overlay를 병합해 커널에 넘깁니다.
3. ③ I2C 컨트롤러 드라이버가 버스(i2c-1)를 등록하면, I2C 코어가 그 버스 노드의 자식 노드를 하나씩 읽어 I2C 장치(`i2c_client`)를 만듭니다. 이름은 `compatible`에서 제조사를 뺀 `hdc1080`, 주소는 `reg`의 0x40입니다. 장치가 등록되면 커널이 uevent(장치 추가 알림)를 사용자 공간에 보내는데, 여기에 `MODALIAS=of:N…T…Cti,hdc1080` 같은 검색 문자열이 들어 있습니다.
4. ④ udev(00장)가 이 MODALIAS로 `modprobe`를 실행하고, `modprobe`는 각 모듈의 alias 목록(`modules.alias`)에서 패턴이 일치하는 모듈을 찾아 로드합니다. 이것이 모듈 자동 로드입니다.
5. ⑤ 로드된 모듈이 드라이버를 버스에 등록하면, 버스가 장치의 `compatible`과 드라이버의 `of_match_table`을 비교해 일치하면 probe를 부릅니다. probe가 성공하면 장치가 그 드라이버에 묶입니다(bind). 장치 하나에는 드라이버 하나만 묶입니다.

### "찾는다"가 두 번 나온다

위 순서에서 `compatible` 문자열로 무언가를 찾는 일이 두 번 일어나는데, 하는 곳과 찾는 대상이 다릅니다.

| | ④ 모듈 찾기 | ⑤ 드라이버 짝짓기 |
| --- | --- | --- |
| 하는 곳 | 사용자 공간(udev, `modprobe`) | 커널 안(버스) |
| 비교하는 것 | 장치의 MODALIAS ↔ 모듈 파일의 alias | 장치의 `compatible` ↔ 등록된 드라이버의 `of_match_table` |
| 결과 | 모듈 파일을 커널에 로드 | 등록된 드라이버의 probe 호출 |

또 이 과정에서 실제 I2C 선(SDA·SCL)에는 아무 신호도 오가지 않습니다. 여기서 "버스"는 장치와 드라이버 목록을 들고 짝을 지어 주는 커널 소프트웨어이고, 실제 I2C 통신은 probe 안에서 드라이버가 처음 시작합니다.

장치와 드라이버 중 어느 쪽이 먼저 등록되든, 버스는 나중에 등록된 쪽을 기준으로 다시 비교합니다. 장치가 먼저면 드라이버 등록 때, 드라이버가 먼저면 장치 등록 때 짝이 지어집니다.

### 실습: 켜 둔 i2c-1 노드를 sysfs에서 읽었다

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

`N=$(…)`는 괄호 안 명령의 결과를 셸 변수 `N`에 넣는 문법이고, 그 뒤로 `$N`이 그 경로로 바뀝니다. DT 문자열 속성은 끝에 NUL(`\0`, 값이 0인 바이트)이 붙고 문자열 목록은 NUL로 구분되므로, `tr '\0' '\n'`으로 NUL을 줄바꿈으로 바꿔 읽었습니다.

| 확인한 것 | 관찰 | 해석 |
| --- | --- | --- |
| 노드 경로 | `axi/pcie@…/rp1/i2c@74000` | 헤더 I2C 컨트롤러가 PCIe 너머 RP1 안에 있다는 구조가 DT 경로에 그대로 나타난다 |
| `compatible` | `snps,designware-i2c` | 이 문자열로 `i2c_designware` 드라이버가 매칭되어 버스 i2c-1을 만들었다 |
| `status` | `okay` | `dtparam=i2c_arm=on`이 적용된 결과다 |
| 자식 노드 | 없음 | 아직 HDC1080을 기술하지 않았으므로 정상이다 |
| (참고) `clock-frequency`, `i2c-scl-rising/falling-time-ns`, `pinctrl-0`, `interrupts`, `clocks` | 파일 존재 | SCL 주파수, 신호 상승·하강 시간, GPIO2·3을 SDA·SCL 기능으로 바꾸는 핀 설정 참조, 컨트롤러의 인터럽트와 입력 클럭 |

### 실습: hdc100x 모듈이 알고 있는 장치 이름

```
$ modinfo -F alias hdc100x
i2c:hdc1080                ← 이름으로 만든 장치와 매칭할 때 쓰는 패턴
...
of:N*T*Cti,hdc1080C*       ← DT 매칭 패턴. N=노드 이름, T=device_type, C=compatible
of:N*T*Cti,hdc1080            * = 아무 문자열. C* 쪽은 compatible이 여러 개일 때
...
acpi*:TXNW1010:*           ← x86 등에서 쓰는 ACPI 매칭
```

커널에는 HDC100x 계열용 드라이버 `hdc100x`가 이미 모듈로 들어 있고, 이 모듈은 `ti,hdc1080`을 포함한 다섯 모델의 패턴을 갖고 있습니다. 따라서 DT에 `compatible = "ti,hdc1080"` 노드를 넣으면 MODALIAS가 이 패턴과 일치하고, udev가 hdc100x를 자동으로 로드합니다. 직접 만든 드라이버가 같은 장치를 맡으려면 이 자동 로드를 먼저 막아야 합니다(이 장 끝의 문제).

## overlay로 노드를 덧붙이기

overlay는 기본 `.dtb` 위에 병합되는 DT 조각입니다.

![기본 DT의 i2c_arm 노드 아래에 overlay의 hdc1080@40 노드가 붙는 병합](assets/07-overlay-merge.svg)

1. ① 기본 DT에는 40핀 헤더의 I2C 버스를 나타내는 노드 `i2c@74000`이 있고, `i2c_arm`이라는 라벨이 붙어 있습니다. 그 아래에 HDC1080 노드는 아직 없습니다.
2. ② overlay는 "어디에"와 "무엇을"을 담은 조각(fragment)입니다. `target = <&i2c_arm>`이 붙일 자리를 라벨로 가리키고(점선), `__overlay__` 안의 `hdc1080@40` 노드가 붙일 내용입니다.
3. ③ 부팅 때 펌웨어가 `target`이 가리키는 노드를 찾아 `__overlay__`의 내용을 그 아래에 붙입니다. 커널이 받는 DT에서는 `hdc1080@40`이 처음부터 I2C 버스 노드의 자식이었던 것처럼 보입니다.

기본 `.dtb` 파일 자체는 바뀌지 않습니다. `config.txt`에서 overlay 줄을 빼고 재부팅하면 ③에서 `hdc1080@40`이 없는 DT가 만들어집니다.

HDC1080 노드를 담은 소스는 `kernel/phase3/hdc1080/envirobot-hdc1080-overlay.dts`이고, Pi에서 `dtc`로 `.dtbo`를 만들어 `/boot/firmware/overlays/`에 두고 `config.txt`에 `dtoverlay=envirobot-hdc1080`을 추가해 적용합니다.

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

- `#address-cells`·`#size-cells`는 DT 규격상 `reg`를 가진 자식이 있는 노드에 있어야 합니다. Pi 5 기본 DT의 i2c@74000 노드에는 이 둘이 없어서 overlay에서 넣었습니다. 빼면 `dtc`가 `reg` 형식을 판단할 수 없다는 경고를 냅니다.
- `status`는 넣지 않았습니다. `status`가 없는 노드는 `okay`로 취급되고, 버스 노드는 이미 `dtparam=i2c_arm=on`이 켜고 있습니다.
- `&i2c_arm { … };`처럼 짧게 쓰는 문법도 컴파일하면 같은 fragment 구조가 됩니다.

### 라벨 참조가 부팅 때 연결되는 순서

1. 컴파일할 때 `dtc`는 `i2c_arm`이 어떤 노드인지 모릅니다. 기본 DT는 이 파일에 없기 때문입니다.
2. `/plugin/`이 있으므로 `dtc`는 오류 대신 `target` 자리를 `0xffffffff`(미정)로 두고, `__fixups__`에 "`i2c_arm` 라벨을 `/fragment@0`의 `target` 속성 0번째 칸에 채워 넣을 것"이라고 기록합니다.
3. 부팅 때 펌웨어가 기본 DT의 `__symbols__`(라벨 → 노드 경로 표)에서 `i2c_arm`을 찾아 그 노드의 phandle 값을 `target`에 채웁니다.
4. 펌웨어가 `__overlay__`의 내용을 대상 노드에 병합한 DT를 커널에 넘깁니다.

### 실습: overlay를 컴파일하고 미해결 참조를 확인했다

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

### 루트에 노드를 붙일 때는 target-path

버튼처럼 I2C 같은 버스에 속하지 않는 장치는 DT 루트(`/`)에 노드를 둡니다(08장의 platform 장치). 루트에는 라벨이 없으므로 `target = <&라벨>` 대신 `target-path = "/"`로 경로를 직접 지정합니다. 소스는 `kernel/phase3/button/envirobot-button-overlay.dts`입니다.

```dts
fragment@0 {
	target-path = "/";                       // 라벨이 아닌 경로로 대상 지정
	__overlay__ {
		envirobot-button {
			compatible = "envirobot,button";
			label = "envirobot-button";
			button-gpios = <&rp1_gpio 17 0>;  // <컨트롤러 핀 플래그>
			debounce-interval = <20>;
		};
	};
};
```

- `button-gpios`의 이름 규칙은 `<기능>-gpios`입니다. 드라이버는 `devm_gpiod_get(dev, "button", …)`처럼 앞부분 `button`만으로 이 속성을 찾습니다.
- 값 `<&rp1_gpio 17 0>`은 "어느 GPIO 컨트롤러의, 몇 번 핀을, 어떤 플래그로"입니다. 칸 수는 컨트롤러 노드의 `#gpio-cells`가 정합니다. 40핀 헤더의 GPIO는 RP1에 있으므로 `rp1_gpio` 라벨을 씁니다. 플래그는 12장에서 액티브 로우·pull-up 값으로 바꿉니다.
- `envirobot,` 접두사는 커널 공식 제조사 목록에 없는 학습용 이름입니다. `dtc`는 이를 검사하지 않습니다.

### 실습: overlay 적용 후 장치는 생겼고, 기존 드라이버가 먼저 붙었다

`.dtbo`를 `/boot/firmware/overlays/`에 복사하고, `config.txt`를 백업한 뒤 마지막 `[all]` 구역에 `dtoverlay=envirobot-hdc1080`을 추가하고 재부팅했습니다.

```
$ ls $(readlink -f /sys/bus/i2c/devices/i2c-1/of_node)
'#address-cells'  '#size-cells'  hdc1080@40  ...   ← overlay가 병합됨
$ ls /sys/bus/i2c/devices/
1-0040  i2c-1  i2c-13  i2c-14                       ← "버스 번호-주소" 형식의 I2C 장치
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
| DT 병합 | `hdc1080@40`, `#address-cells`, `#size-cells` 추가 | 펌웨어가 `__fixups__`를 풀어 overlay를 i2c@74000에 병합했다 |
| 장치 생성 | `1-0040`, 이름 `hdc1080` | I2C 코어가 자식 노드로 I2C 장치를 만들었다 |
| 검색 키 | `of:Nhdc1080T(null)Cti,hdc1080` | hdc100x의 alias `of:N*T*Cti,hdc1080`과 일치한다 |
| 자동 로드 | `hdc100x`와 의존 모듈 `industrialio` 등이 로드됨 | udev가 MODALIAS로 `modprobe`를 실행했다 |
| 바인딩 | `driver` → `drivers/hdc100x`, `i2cdetect`가 `UU` | 장치가 hdc100x에 묶였다. `UU`는 커널 드라이버가 쓰는 주소라 검사를 건너뛰었다는 뜻이다 |

`lsmod`의 셋째 열은 그 모듈을 쓰고 있는 다른 모듈 수입니다. hdc100x는 측정값을 IIO(Industrial I/O, 센서·ADC용 커널 서브시스템) 방식으로 내보내므로 `industrialio` 모듈들이 함께 로드되었습니다.

### 문제: 기존 hdc100x 드라이버가 HDC1080을 먼저 차지했다

- 환경: Raspberry Pi 5, Raspberry Pi OS(Debian 13), 커널 `6.18.50+rpt-rpi-2712`, `dtparam=i2c_arm=on`, overlay `envirobot-hdc1080`(`compatible = "ti,hdc1080"`, `reg = <0x40>`)
- 증상: 재부팅 후 직접 만든 드라이버를 올리기 전에 이미 `hdc100x`가 로드되어 있고, `1-0040/driver`가 `hdc100x`를 가리키며, `i2cdetect`에서 0x40이 `UU`로 표시되었습니다.
- 원인(확인됨): 장치의 MODALIAS `of:Nhdc1080T(null)Cti,hdc1080`이 커널에 기본 포함된 `hdc100x.ko`의 alias `of:N*T*Cti,hdc1080`과 일치해 udev가 자동 로드했습니다. 장치 하나에는 드라이버 하나만 묶이므로 직접 만든 드라이버의 probe 기회가 없어졌습니다.
- 확인 과정: `modinfo -F alias hdc100x`, `cat …/1-0040/modalias`, `lsmod | grep hdc`, `readlink …/1-0040/driver`, `i2cdetect -y 1 0x40 0x40`
- 해결과 이유: `/etc/modprobe.d/envirobot-blacklist-hdc100x.conf`에 `blacklist hdc100x` 한 줄을 두었습니다. `/etc/modprobe.d/`는 `modprobe`가 읽는 설정 폴더이고, blacklist는 alias로 들어온 로드 요청(udev의 자동 로드)만 무시하게 합니다. 이름을 직접 지정한 `modprobe hdc100x`는 막지 않습니다. DT의 표준 바인딩 `ti,hdc1080`은 그대로 두고 자동 로드 경로 하나만 끊는 방법이라 골랐습니다(아래 "결정과 주의점").
- 재검증: 재부팅 후 장치는 남고 드라이버만 묶이지 않았습니다.

```
$ ls /sys/bus/i2c/devices/
1-0040  i2c-1  i2c-13  i2c-14          ← 장치는 DT 노드로부터 그대로 생성됨
$ lsmod | grep hdc
(출력 없음)                              ← udev의 자동 로드가 막힘
$ readlink /sys/bus/i2c/devices/1-0040/driver; echo "종료 코드: $?"
종료 코드: 1                             ← driver 링크 없음 = 어떤 드라이버에도 묶이지 않음
$ i2cdetect -y -r 1 0x40 0x40
40: 40                                   ← 묶인 드라이버가 없어 검사됨(UU 아님), 센서가 응답
```

`echo "종료 코드: $?"`의 `$?`는 바로 앞 명령의 종료 코드(0이면 성공, 0이 아니면 실패)로 바뀌는 셸 변수입니다.

## 결정과 주의점

- 커널에 이미 있는 HDC1080용 드라이버 `hdc100x`(`CONFIG_HDC100X=m`)와 겹치지 않게 하는 방법으로 세 가지를 비교해 blacklist를 골랐습니다.
  - blacklist(선택): DT는 표준 바인딩 `ti,hdc1080`을 그대로 쓰고, 설정 한 줄로 hdc100x 자동 로드만 막습니다. 파일을 지우면 원래대로 돌아가고, AOSP로 옮길 때는 커널 설정에서 `CONFIG_HDC100X`를 빼는 것으로 같은 결정을 반영할 수 있습니다.
  - 자체 compatible(`envirobot,hdc1080` 등): 시스템 설정은 바꾸지 않지만, 공식 바인딩이 아닌 임의 제조사 접두사를 쓰게 됩니다.
  - 기존 hdc100x 사용: 바로 동작하지만, 직접 I2C 드라이버를 구현한다는 학습 목표와 맞지 않습니다.
- overlay는 라벨 `i2c_arm`을 대상으로 합니다. Pi 기본 DT가 모델과 관계없이 헤더 I2C 버스에 붙여 두는 라벨이라, 노드 경로를 직접 적지 않아도 됩니다.
- `dtc`를 직접 실행하면 `#include`된 매크로(`GPIO_ACTIVE_HIGH` 등)를 처리하지 못하므로 overlay의 GPIO 플래그는 숫자로 적습니다.

## 이 장에서 쓴 명령어

| 명령 | 하는 일 | 되돌리기 |
| --- | --- | --- |
| `N=$(readlink -f /sys/bus/i2c/devices/i2c-1/of_node)` | i2c-1 버스를 만든 DT 노드의 실제 경로를 변수 `N`에 저장한다 | — |
| `tr '\0' '\n' < $N/compatible` | DT 문자열 속성의 NUL 구분자를 줄바꿈으로 바꿔 출력한다 | — |
| `modinfo -F alias hdc100x` | 모듈이 자동 로드될 때 비교되는 alias 패턴만 출력한다 | — |
| `dtc -@ -I dts -O dtb -o envirobot-hdc1080.dtbo envirobot-hdc1080-overlay.dts` | overlay 소스를 이진 `.dtbo`로 컴파일한다. `-@`는 라벨 정보를 포함한다 | — (파일 생성) |
| `dtc -I dtb -O dts 파일.dtbo` | 이진 DT를 소스 형식으로 풀어 본다 | — |
| `sudo cp /boot/firmware/config.txt /boot/firmware/config.txt.bak` | 부팅 설정을 바꾸기 전에 백업한다 | — |
| `echo 'dtoverlay=envirobot-hdc1080' \| sudo tee -a /boot/firmware/config.txt` | 부팅 설정 끝(`[all]` 구역)에 overlay 적용 줄을 추가한다. `tee -a`는 파일 끝에 덧붙인다 | 백업한 `config.txt`로 복원, `.dtbo` 삭제 후 재부팅 |
| `echo 'blacklist hdc100x' \| sudo tee /etc/modprobe.d/envirobot-blacklist-hdc100x.conf` | hdc100x의 alias 기반 자동 로드를 막는 modprobe 설정을 만든다 | 그 파일 삭제 후 재부팅 |
| `i2cdetect -y -r 1 0x40 0x40` | 0x40 한 주소만 1바이트 읽기 방식(`-r`)으로 검사한다 | — |
