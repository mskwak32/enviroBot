# Phase 3-1-4 — Platform Driver

## 배운 내용

### platform 장치와 platform 버스

![Platform 장치와 I2C 장치의 차이](assets/3-platform-vs-i2c.svg)

platform 장치(`struct platform_device`)는 I2C·USB·PCIe처럼 주소를 불러 찾을 수 있는 버스 위에 있지 않은 장치를 디바이스 모델에 올리기 위한 커널 장치 객체입니다. 3-1-2의 "장치의 세 층"에서 ② 커널 장치 객체의 한 종류이며, 공통 부분 `struct device`에 레지스터 주소·IRQ 같은 자원 목록을 덧붙인 구조입니다. SoC 안의 블록(예: `1f00074000.i2c` 컨트롤러)이나 GPIO 핀에 직접 연결된 버튼·LED가 여기에 속합니다.

platform 버스(`platform_bus_type`)는 실제 배선이 아닌 소프트웨어 버스입니다. 디바이스 모델은 "장치는 버스에 속하고 버스가 드라이버와 짝짓는다"는 구조이므로, 실제 버스가 없는 장치도 이 구조에 맞추려고 만든 가상 버스입니다. 짝짓는 규칙은 I2C와 같아서, DT `compatible`과 드라이버의 `of_match_table`을 비교해 일치하면 probe를 호출합니다.

#### 왜 필요한가: 버스가 없는 장치도 드라이버의 틀에 올리기 위해

리눅스 드라이버의 틀(디바이스 모델)은 "장치 객체와 드라이버가 같은 버스에 등록되면, 버스가 짝을 지어 probe를 부른다"는 한 가지 방식으로만 동작합니다. 매칭, probe/remove, `devm` 자동 해제, sysfs의 `driver` 링크, 부모·자식 순서에 따른 전원 관리가 모두 이 틀 위에 있습니다. 그래서 장치는 반드시 **어떤 버스의 장치 객체**여야 이 기능들을 쓸 수 있습니다.

I2C 센서는 I2C 버스가 있으니 `i2c_client`가 되면 됩니다. 그런데 SoC 안의 I2C 컨트롤러 회로 자체, GPIO 핀에 연결된 버튼처럼 **올라탈 버스가 없는 장치**도 있습니다. 이들을 위해 커널이 만든 가상의 버스가 platform 버스이고, 그 위의 장치 객체가 platform 장치입니다. 한 문장으로 줄이면 "주소로 찾을 수 없어 DT 기술만으로 존재를 아는 장치를, 다른 장치와 똑같이 버스·매칭·probe의 틀에 올리기 위한 장치 객체"입니다.

platform 장치가 없다면 드라이버는 Phase 2의 ebchar처럼 모듈 init에서 하드웨어를 직접 잡아야 합니다. 예를 들어 I2C 컨트롤러 드라이버가 init에서 레지스터 주소 `0x1f00074000`과 인터럽트 번호를 코드에 직접 적어 쓰는 방식입니다. 그러면 다음 문제가 생깁니다.

| platform 장치가 없으면 | platform 장치가 있으면 |
| --- | --- |
| 주소·IRQ 번호가 드라이버 코드에 박혀, 보드가 바뀌면 코드를 고쳐야 함 | 주소·IRQ는 DT에 두고 드라이버는 `platform_get_irq()` 등으로 받기만 함. 같은 드라이버가 여러 보드에서 동작 |
| 하드웨어가 없어도 모듈만 올리면 init이 실행됨 | DT에 노드가 있을 때만 매칭되어 probe가 불림 |
| probe/remove가 없어 연결을 풀거나(unbind) `devm`으로 자동 정리할 수 없음 | probe/remove, `devm`, `driver` 링크를 그대로 씀 |
| sysfs 부모·자식 관계가 없어, 그 아래 생길 장치(`i2c-1`, `1-0040`)의 부모가 없음 | `1f00074000.i2c` → `i2c-1` → `1-0040`처럼 계층이 생겨 전원 관리와 정리 순서를 커널이 알 수 있음 |

#### I2C 경로와 다른 세 가지

1. 장치를 만드는 주체와 시점: I2C 장치는 컨트롤러가 어댑터를 등록할 때 I2C 코어가 만들었습니다. platform 장치는 부팅 때 OF 코어(커널의 DT 처리 코드)가 `of_platform_populate()`로 루트(`/`)의 자식 중 `compatible`이 있는 노드(그리고 `simple-bus` 노드의 자식)마다 만듭니다.
2. `reg`의 뜻: I2C의 `reg`는 버스 위 주소였지만, platform의 `reg`는 CPU가 직접 접근하는 레지스터의 메모리 주소와 크기이고, 없어도 됩니다.
3. 하드웨어 접근: I2C 드라이버는 어댑터에 전송을 부탁했지만(`i2c_smbus_*`), platform 드라이버는 DT가 알려 준 자원(resource)을 받아 직접 다룹니다.

| 자원 | 얻는 함수 | DT 속성 |
| --- | --- | --- |
| 레지스터 메모리 영역 | `devm_platform_ioremap_resource()` | `reg` |
| 인터럽트 번호 | `platform_get_irq()` | `interrupts` |
| GPIO 핀 | `devm_gpiod_get()` | `<이름>-gpios` |
| 설정값(숫자·문자열) | `device_property_read_u32()`, `device_property_read_string()` | 임의의 속성 |

### 실습 드라이버의 구조

소스는 `kernel/phase3/button/`에 있습니다. overlay `envirobot-button-overlay.dts`, 드라이버 `envirobot_button.c`, `Makefile`이며 모두 Pi에서 빌드합니다. 3.2의 GPIO 버튼 드라이버가 이 코드를 이어받아 IRQ·debounce·사용자 공간 전달을 더할 예정이라, 처음부터 버튼 이름으로 만들었습니다.

#### overlay: target 대신 target-path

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

- 루트 노드에는 라벨이 없으므로 3-1-2의 `target = <&i2c_arm>` 대신 `target-path = "/"`로 경로를 직접 지정합니다.
- `button-gpios`의 이름 규칙은 `<기능>-gpios`입니다. 드라이버는 `devm_gpiod_get(dev, "button", …)`처럼 앞부분 `button`만으로 이 속성을 찾습니다.
- 값 `<&rp1_gpio 17 0>`은 "어느 GPIO 컨트롤러의, 몇 번 핀을, 어떤 플래그로"입니다. 칸 수는 컨트롤러 노드의 `#gpio-cells`가 정합니다. 플래그 0은 액티브 하이(전압 High = 논리 1)입니다. 보통 `GPIO_ACTIVE_HIGH` 매크로를 쓰지만, `dtc`를 직접 실행하면 `#include`된 매크로를 처리하지 못하므로 숫자로 적었습니다.
- 40핀 헤더의 GPIO는 RP1에 있으므로 `rp1_gpio` 라벨을 씁니다. 같은 보드에 `gpio`라는 라벨도 있지만, 이름만 보고 고르지 않고 가리키는 경로로 확인합니다.
- `envirobot,` 접두사는 커널 공식 제조사 목록에 없는 학습용 이름입니다. `dtc`는 이를 검사하지 않습니다.

#### platform_driver와 probe

`struct platform_driver`의 구성은 `struct i2c_driver`와 거의 같습니다. `.driver.name`, `.driver.of_match_table`, `.probe`, `.remove`가 있고, `module_platform_driver()`가 init·exit에서 `platform_driver_register()`·`platform_driver_unregister()`를 호출하는 코드를 만듭니다. 커널 6.18에서 `probe`는 `int probe(struct platform_device *pdev)`, `remove`는 `void`를 돌려줍니다.

probe는 다음 순서로 자원을 얻습니다.

1. `devm_kzalloc()`: 장치별 데이터.
2. `device_property_read_string(dev, "label", …)`, `device_property_read_u32(dev, "debounce-interval", …)`: DT 속성. 선택 속성이므로 없으면 기본값을 둡니다. `device_property_*` 함수는 DT뿐 아니라 ACPI 등 다른 펌웨어 기술 방식에서도 같은 코드로 동작하는 통합 API입니다.
3. `devm_gpiod_get(dev, "button", GPIOD_IN)`: `button-gpios`가 가리키는 핀을 **이 장치가 쓴다고 등록**하고, 입력으로 설정한 GPIO 서술자(`struct gpio_desc`)를 돌려받습니다. 이미 다른 드라이버가 등록한 핀이면 실패합니다. 이것이 "자원 획득"의 의미입니다. 핀을 독점해 두 드라이버가 같은 핀을 동시에 제어하지 못하게 합니다.
4. `gpiod_get_value_cansleep()`: 현재 논리 레벨(0 또는 1)을 읽습니다. GPIO 컨트롤러 중에는 I2C로 연결된 확장 칩처럼, 값을 읽으려면 버스로 요청을 보내고 응답을 기다리는 동안 잠들어야 하는 것이 있습니다. 그래서 커널은 읽기 함수를 둘로 나눕니다.
   - `gpiod_get_value()`: 잠들지 않는 함수입니다. 인터럽트 핸들러처럼 잠들 수 없는 곳에서도 부를 수 있지만, 잠드는 컨트롤러에는 쓸 수 없습니다.
   - `gpiod_get_value_cansleep()`: 필요하면 잠드는 함수입니다. 어느 컨트롤러에든 쓸 수 있지만, 잠들어도 되는 곳에서만 불러야 합니다.

   probe는 잠들어도 되는 곳이므로 `_cansleep` 판을 쓰면 RP1이 어느 종류인지 따질 필요가 없습니다. "잠들어도 되는 곳"이 무엇인지는 3-2-2의 문맥 절에서 다룹니다.

#### 실습: 루트 노드가 platform 장치가 되고, 우리 드라이버가 묶였다

overlay를 `config.txt`에 추가하고 재부팅한 뒤, 모듈을 올리기 전과 후를 비교했습니다.

```
(모듈 로드 전)
$ ls /sys/bus/platform/devices/ | grep envirobot
envirobot-button                              ← OF 코어가 루트 자식 노드로 만든 platform 장치
$ readlink /sys/bus/platform/devices/envirobot-button/driver; echo "종료 코드: $?"
종료 코드: 1                                    ← 장치만 있고 드라이버 없음

(sudo insmod envirobot_button.ko)
$ dmesg | tail -1
envirobot-button envirobot-button: probed label=envirobot-button debounce=20ms level=0
└ 드라이버 이름   └ 장치 이름(노드 이름)    └ DT 속성 두 개를 읽음      └ GPIO17 현재 레벨
$ readlink /sys/bus/platform/devices/envirobot-button/driver
../../../bus/platform/drivers/envirobot-button
$ pinctrl get 17
17: ip    pd | lo // GPIO17 = input             ← 입력(ip), pull-down(pd), Low(lo)

(sudo rmmod envirobot_button)
$ dmesg | tail -1
envirobot-button envirobot-button: removed
```

| 확인한 것 | 관찰 | 해석 |
| --- | --- | --- |
| 장치 생성 | 로드 전에 이미 `envirobot-button` 존재 | platform 장치는 드라이버와 무관하게 부팅 때 DT에서 만들어짐 |
| 매칭·bind | `driver` → `bus/platform/drivers/envirobot-button` | I2C와 같은 compatible 매칭이 platform 버스에서 일어남 |
| 속성 | `label=envirobot-button debounce=20ms` | `device_property_read_*`가 overlay의 값을 읽음 |
| GPIO 읽기 | `level=0`, `pinctrl`의 `pd \| lo`와 일치 | 배선하지 않은 핀이 기본 pull-down으로 Low. `devm_gpiod_get()`과 읽기가 성공 |
| remove | `removed` | `rmmod` → `platform_driver_unregister()` → remove |

sysfs 경로가 I2C(`../../../../../../../bus/i2c/…`)보다 짧은 것은 이 장치가 루트 바로 아래(`/sys/devices/platform/envirobot-button`)에 있기 때문입니다.

remove에서는 해제할 것이 없습니다. 메모리와 GPIO 모두 `devm_` 함수로 얻었으므로 연결이 풀릴 때 커널이 등록 역순으로 자동 해제합니다.

#### 포인터에 담긴 오류: IS_ERR와 PTR_ERR

`devm_kzalloc()`은 실패하면 `NULL`을 돌려주지만, `devm_gpiod_get()`은 실패 이유를 포인터 값 자체에 담아 돌려줍니다. 커널 주소 공간의 맨 끝(약 4095개 주소)은 실제 객체가 놓이지 않으므로, 커널은 `-EBUSY` 같은 음수 오류 번호를 그 범위의 포인터 값으로 바꿔(`ERR_PTR()`) 돌려주는 관례를 씁니다.

- `IS_ERR(p)`: 포인터가 그 오류 범위에 있는지 검사
- `PTR_ERR(p)`: 포인터를 다시 오류 번호로 변환

그래서 `NULL` 검사로는 실패를 잡을 수 없고, 함수마다 실패를 `NULL`로 알리는지 `ERR_PTR`로 알리는지 문서를 보고 맞춰 검사해야 합니다.

### devm — 연결이 풀릴 때 자동으로 돌려주는 자원

![devm 목록이 쌓이고 역순으로 해제되는 순서](assets/3-devm.svg)

devm은 device-managed(장치가 관리하는)의 줄임말로, 커널의 devres(device resource) 기능을 쓰는 함수들의 접두사입니다. `devm_`으로 얻은 자원은 **드라이버와 장치의 연결이 풀릴 때 커널이 자동으로 돌려줍니다.** 연결이 풀리는 때는 remove가 불릴 때(`rmmod`, sysfs unbind)와 probe가 실패했을 때입니다.

#### 동작 순서

1. 공통 부분 `struct device`마다 devres 목록이 하나 있습니다.
2. `devm_kzalloc()`, `devm_gpiod_get()` 같은 함수는 자원을 얻는 동시에 "이 자원을 돌려주는 방법"(`kfree`, `gpiod_put` 등)을 그 장치의 목록 끝에 추가합니다.
3. 연결이 풀리면 드라이버 코어가 remove를 호출하고, remove가 끝난 **뒤에** 목록을 끝에서부터 실행합니다. 나중에 얻은 것을 먼저 돌려주는 순서(LIFO, Last In First Out)라서, 뒤에 얻은 자원이 앞의 자원에 기대고 있어도 안전합니다.
4. probe가 중간에 오류를 돌려주면 그때까지 쌓인 목록만 같은 방식으로 실행됩니다.

#### 필요한 이유: 해제 코드의 실수를 줄인다

devm 없이 쓰면 probe의 실패 지점마다 그 앞에서 얻은 것을 역순으로 직접 풀어야 하고, remove에서도 같은 해제를 반복해야 합니다.

```c
/* devm 없이 */                              /* devm으로 (envirobot_button.c) */
btn = kzalloc(sizeof(*btn), GFP_KERNEL);     btn = devm_kzalloc(dev, sizeof(*btn), GFP_KERNEL);
if (!btn) return -ENOMEM;                    if (!btn) return -ENOMEM;
btn->gpio = gpiod_get(dev, "button", ...);   btn->gpio = devm_gpiod_get(dev, "button", ...);
if (IS_ERR(btn->gpio)) {                     if (IS_ERR(btn->gpio))
    kfree(btn);          /* 빠뜨리면 누수 */       return dev_err_probe(...);
    return PTR_ERR(btn->gpio);
}
...                                          ...
remove: gpiod_put(btn->gpio); kfree(btn);    remove: 해제할 것 없음
```

자원이 늘어날수록 왼쪽 방식은 실패 경로가 길어지고, 하나라도 빠뜨리면 메모리 누수나 "핀이 계속 점유된 상태"가 남습니다. Phase 2의 ebchar가 init 실패 경로를 `goto`로 역순 정리했던 것을 devm이 대신해 준다고 보면 됩니다.

#### 실습: 드라이버가 GPIO17을 점유하고, rmmod 후 devm이 반납했다

GPIO 사용자 공간 도구 libgpiod(v2)의 `gpioinfo`(GPIO 줄마다 방향과 사용자 표시)와 `gpioget`(줄을 잠깐 요청해 값을 읽고 반납)로 확인했습니다.

```
(sudo insmod envirobot_button.ko)
$ gpioinfo | grep '"GPIO17"'
        line  17:       "GPIO17"                input consumer="button"
                                                      └ devm_gpiod_get(dev, "button", …)의 이름
$ gpioget GPIO17; echo "종료 코드: $?"
gpioget: unable to request lines: Device or resource busy
종료 코드: 1                                ← 커널 드라이버가 점유 중이라 요청 거부(EBUSY)

(sudo rmmod envirobot_button)
$ gpioinfo | grep '"GPIO17"'
        line  17:       "GPIO17"                input      ← consumer 사라짐
$ gpioget GPIO17; echo "종료 코드: $?"
"GPIO17"=inactive                           ← 요청 성공, 논리값 0(액티브 하이 기준 Low)
종료 코드: 0
```

| 확인한 것 | 관찰 | 해석 |
| --- | --- | --- |
| 점유 | `consumer="button"` | `devm_gpiod_get()`이 핀을 이 장치의 것으로 등록. 사용자 이름은 드라이버 이름이 아니라 함수에 넘긴 `"button"` |
| 독점 | `gpioget`이 `Device or resource busy` | 점유된 핀은 다른 드라이버는 물론 사용자 공간 프로그램도 가져갈 수 없음 |
| 반납 | rmmod 후 consumer 없음, `gpioget` 성공 | 우리 코드에는 반납 코드가 없지만 remove 뒤 devm 목록이 `gpiod_put`을 실행 |
| 값 | `inactive` | libgpiod v2는 논리값을 `active`(1)/`inactive`(0)로 표시. probe의 `level=0`, `pinctrl`의 `lo`와 일치 |

#### 주의할 점

- 모든 함수에 devm 판이 있지는 않습니다. 3-1-3의 `misc_register()`에는 없어서 remove에서 `misc_deregister()`를 직접 불렀습니다. 이렇게 직접 해제하는 것은 remove 안에서, devm 해제는 remove가 끝난 뒤에 일어나므로 "입구를 먼저 닫고, 메모리는 나중에 해제"하는 순서가 저절로 맞습니다.
- devm 자원의 수명은 **드라이버와 장치의 연결**에 묶입니다. 사용자 프로그램이 파일을 열어 둔 기간과는 무관합니다. 그래서 파일이 열린 채 연결이 풀리면 devm 메모리가 먼저 해제될 수 있습니다(3-1-3 "결정과 주의점"의 unbind 한계).
- devm은 모듈 init·exit에서 쓰는 것이 아니라, 장치가 있는 probe 안에서 씁니다. 목록이 `struct device`에 달려 있기 때문입니다.

## 결정과 주의점

- Platform Driver 실습에서는 DT 속성과 GPIO 입력 자원을 얻는 방식(B안)을 골랐습니다. 레지스터 메모리를 직접 매핑하는 실습은 이미 다른 드라이버가 쓰는 영역을 건드릴 위험이 있어 하지 않습니다.
- GPIO17(물리 핀 11)은 버튼 핀 후보입니다. 옆 9번이 GND라 택트 스위치를 연결하기 쉽습니다. 실제 핀은 3.2에서 실물과 함께 확정합니다.
- 이번 실습은 배선하지 않은 핀을 입력으로 읽기만 하므로, 읽은 값은 핀의 기본 pull 설정에 따라 정해질 뿐 의미는 없습니다. 값의 의미는 3.2에서 pull-up과 버튼을 연결한 뒤 다룹니다.

## 사용한 명령어

| 명령 | 하는 일 | 되돌리기 |
| --- | --- | --- |
| `od -An -tx1 '…/rp1/gpio@d0000/#gpio-cells'` | DT 숫자 속성을 바이트 단위 16진수로 출력. `-An`은 주소 열 생략, `-tx1`은 1바이트씩 16진수 | — |
| `pinctrl get 17` | GPIO17의 기능·pull·현재 레벨 표시 | — |
| `dtc -@ -I dts -O dtb -o envirobot-button.dtbo envirobot-button-overlay.dts` | platform 노드 overlay 컴파일 | — (파일 생성) |
| `echo 'dtoverlay=envirobot-button' \| sudo tee -a /boot/firmware/config.txt` | 부팅 설정에 overlay 추가 | 백업한 `config.txt`로 복원, `.dtbo` 삭제 후 재부팅 |
| `ls /sys/bus/platform/devices/ \| grep envirobot` | DT로 생긴 platform 장치 확인 | — |
| `sudo insmod envirobot_button.ko` / `sudo rmmod envirobot_button` | platform 드라이버 로드·제거 | 서로가 되돌리기 |
| `gpioinfo \| grep '"GPIO17"'` | GPIO17의 방향과 사용 중인 consumer 확인 | — |
| `gpioget GPIO17` | 이름으로 GPIO 줄을 잠깐 요청해 값을 읽고 반납. 점유 중이면 거부됨 | — |
