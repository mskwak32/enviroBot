# Phase 1 — Linux 커널 기초

## 한눈에 보기

이 Phase의 핵심은 세 문장입니다.

1. 컴퓨터 안의 코드는 **사용자 공간**(권한 낮음)과 **커널 공간**(권한 높음)으로 나뉩니다.
2. 사용자 공간 프로그램은 **시스템 콜**이라는 공식 창구로만 커널에 일을 부탁할 수 있습니다.
3. **커널 모듈**은 커널을 다시 빌드하지 않고 실행 중인 커널에 나중에 끼워 넣는 커널 코드이며, 그 커널과 **정확히 맞게** 빌드해야 들어갑니다.

| 용어 | 한 줄 정의 | 비유 |
| --- | --- | --- |
| 사용자 공간 | 일반 프로그램이 낮은 권한으로 실행되는 영역 | 은행 고객 창구 앞 |
| 커널 공간 | 커널과 드라이버가 높은 권한으로 실행되는 영역 | 은행 금고가 있는 직원 구역 |
| 시스템 콜 | 사용자 공간이 커널에 작업을 요청하는 공식 창구 | 번호표를 뽑고 창구에 요청서 내기 |
| 커널 모듈(`.ko`) | 실행 중인 커널에 나중에 넣고 뺄 수 있는 커널 코드 | 직원 구역에 새로 투입되는 직원 |
| vermagic | 모듈이 어떤 커널용으로 빌드됐는지 적은 문자열 | 직원 출입증에 적힌 소속 |

## 배운 내용

### 커널 공간과 사용자 공간

![사용자 공간과 커널 공간](assets/1-user-kernel-space.svg)

CPU는 프로그램을 두 가지 권한 수준으로 실행합니다. ARM64(Raspberry Pi 5의 CPU 구조)에서는 일반 프로그램이 EL0(Exception Level 0, 사용자 공간)에서, 커널이 EL1(커널 공간)에서 동작합니다. 숫자가 클수록 권한이 높습니다.

- 사용자 공간 프로그램은 **자기 메모리만** 접근할 수 있고, 하드웨어를 직접 다룰 수 없습니다.
- 커널 공간 코드는 **모든 메모리와 장치**에 접근할 수 있습니다.

#### 나누는 이유: 보호

보호를 위해서입니다. 프로그램 하나가 잘못된 메모리를 건드리면 커널이 그 프로세스만 종료하고 시스템 전체는 유지됩니다. 만약 모든 프로그램이 커널 권한으로 돈다면, 브라우저의 버그 하나가 디스크 내용을 망가뜨리거나 시스템 전체를 멈출 수 있습니다. 반대로 커널 공간에서 실행되는 코드(커널, 드라이버, 커널 모듈)의 버그는 시스템 전체를 멈출 수 있습니다. 그래서 커널 모듈은 사용자 프로그램보다 훨씬 조심해서 작성해야 합니다.

#### EnviroBot에서는 어디에 있나

Phase 1~3의 모듈과 드라이버(센서, 버튼, 서보)는 커널 공간에, Phase 5~6의 HAL·SystemService·앱은 사용자 공간에 있습니다. 두 세계를 잇는 것이 다음 절의 시스템 콜입니다.

#### sudo로 실행해도 사용자 공간이다

`sudo`로 실행한 프로그램도 사용자 공간입니다. `sudo`는 "root 사용자로 실행"이라는 뜻이지 CPU 권한 수준(EL1)을 바꾸지 않습니다. root는 커널이 허락하는 일이 많을 뿐, 여전히 시스템 콜로 커널에 부탁해야 합니다.

### 시스템 콜

![시스템 콜 한 번의 왕복](assets/1-syscall-flow.svg)

사용자 공간 프로그램이 파일 읽기나 장치 제어처럼 권한이 필요한 작업을 커널에 요청하는 공식 창구입니다.

#### read() 한 번이 지나가는 길

1. 프로그램이 libc(C 표준 라이브러리)의 `read()` 같은 함수를 부릅니다. 겉보기에는 일반 함수 호출입니다.
2. libc가 시스템 콜 번호와 인자를 CPU 레지스터에 넣고, ARM64의 `svc` 명령을 실행합니다. 이 순간 CPU가 EL0에서 EL1로 바뀌며 커널 코드로 들어갑니다.
3. 커널은 인자가 올바른지 검증한 뒤 작업합니다(파일 읽기, 장치 제어 등).
4. 커널은 결과를 **반환값**으로 돌려주고 CPU는 다시 EL0으로 돌아옵니다.

#### 일반 함수 호출과 무엇이 다른가

일반 함수 호출은 같은 권한 수준 안에서 코드 위치만 옮겨 갑니다. 시스템 콜은 CPU 권한 수준이 바뀌고 커널이 인자를 검증하므로 비용이 더 큽니다.

#### Android 앱도 같은 길을 지난다

Android 앱의 `FileInputStream.read()`도 Java → JNI(Java가 C/C++ 코드를 부르는 방법) → bionic libc(Android의 C 라이브러리) `read()` → 시스템 콜 → 커널 순서로 내려갑니다. Phase 2에서 만드는 Character Device 드라이버는 이 `read()`/`write()` 시스템 콜을 커널 쪽에서 받아 처리하는 코드입니다.

### strace로 본 시스템 콜

`strace`는 프로그램이 부르는 시스템 콜과 인자, 반환값을 한 줄씩 보여 주는 도구입니다. `strace cat /etc/hostname`을 관찰한 결과에서 확인한 점은 다음과 같습니다.

- 프로그램 본체보다 먼저 동적 링커(프로그램이 쓰는 공유 라이브러리를 찾아 메모리에 올리는 프로그램)가 `/etc/ld.so.cache`와 `libc.so.6`을 엽니다. `libc.so.6`의 첫 832바이트는 `\177ELF`로 시작하는 ELF 헤더(Linux 실행 파일·라이브러리 형식의 머리말)입니다.
- 파일 디스크립터(fd)는 열린 파일을 가리키는 번호입니다. 0·1·2는 표준 입력·출력·오류로 이미 쓰이므로, 새로 연 파일은 비어 있는 가장 작은 번호인 3을 받습니다.
- `read(3, ..., 262144) = 12`: 최대 256KiB를 요청했지만 파일 크기만큼인 12바이트를 읽었습니다. 이어서 `read`가 0을 돌려주면 파일 끝(EOF)입니다.
- `write(1, ..., 12)`: 표준 출력(fd 1), 즉 터미널에 12바이트를 씁니다.
- 반환값이 음수이면 오류이며, 시스템 콜 결과는 항상 반환값으로 성공·실패를 판단합니다.

#### strace 한 줄 읽는 법

```
read(3, "raspberrypi\n", 262144) = 12
│    │  │                │         └ 반환값: 실제로 읽은 바이트 수 (0이면 EOF, 음수면 오류)
│    │  │                └ 최대 몇 바이트까지 읽을지
│    │  └ 읽은 내용이 담긴 버퍼
│    └ 어느 열린 파일인지 (fd)
└ 시스템 콜 이름
```

### 커널 모듈 빌드에 필요한 조건

커널 모듈은 실행 중인 커널에 나중에 넣는 커널 코드입니다. 파일 확장자는 `.ko`(kernel object)입니다. 커널 전체를 다시 빌드하고 재부팅하지 않아도 기능을 추가하거나 뺄 수 있어서, 드라이버 개발과 학습에 씁니다.

#### 왜 커널과 정확히 맞아야 하나

모듈은 커널의 내부 구조체와 함수를 직접 씁니다. 그래서 **실행 중인 커널과 같은 버전·설정의 헤더**(커널의 구조체와 함수 선언이 들어 있는 파일들)로 빌드해야 합니다. 버전이 다르면 로드가 거부되거나, 구조체 배치가 달라 엉뚱한 메모리를 읽고 쓰는 오동작이 생길 수 있습니다. 비유하자면, 같은 회사라도 사무실 배치가 바뀐 건물에 예전 도면을 들고 들어간 직원과 같습니다.

#### 맞는지 확인하는 곳

- `/lib/modules/$(uname -r)/build`: 현재 커널용 헤더와 빌드 스크립트 위치를 가리키는 링크입니다. 모듈의 Makefile은 이 경로를 통해 커널 빌드 시스템(Kbuild)을 호출합니다.
- `/proc/version`: 커널이 만들어 보여 주는 가상 파일입니다. 커널 버전과 커널을 빌드한 컴파일러가 나옵니다.
- `/boot/config-<버전>`: 커널 빌드 설정입니다. `CONFIG_MODULES=y`는 모듈 로드 지원, `CONFIG_MODULE_UNLOAD=y`는 언로드 지원을 뜻합니다.

### 모듈의 구조와 생명주기

![커널 모듈의 생명주기](assets/1-module-lifecycle.svg)

#### main() 대신 init과 exit

일반 C 프로그램은 `main()`부터 실행되고 끝나면 종료됩니다. 모듈에는 `main()`이 없습니다. 대신 로드될 때 부를 init 함수와 제거될 때 부를 exit 함수를 `module_init()`/`module_exit()`로 **커널에 등록**해 두면, 커널이 정해진 시점에 부릅니다. 모듈은 init이 끝난 뒤에도 커널 안에 남아 있다가, 누군가 자기 기능을 호출하면 동작합니다.

#### insmod: 로드 순서

1. 커널이 `.ko`를 메모리에 올립니다.
2. vermagic과 함수별 CRC를 비교해 이 커널용인지 검사합니다. 맞지 않으면 거부합니다.
3. 모듈 파라미터 값을 변수에 넣습니다.
4. init 함수를 부릅니다. init이 0을 반환해야 로드가 완료됩니다. 음수(오류)를 반환하면 로드가 실패하고 모듈은 메모리에서 지워집니다.

#### rmmod: 제거 순서

exit 함수를 부르고 메모리를 해제합니다. `module_exit`이 없으면 커널이 정리 방법을 몰라 `rmmod`를 거부합니다.

#### 코드에 쓰인 표시와 함수

- `__init`/`__exit`: 한 번만 쓰이는 코드를 별도 영역에 두어, init 코드는 로드 후 메모리에서 버립니다.
- `pr_info()`: 커널 로그 링 버퍼(크기가 정해진 원형 기록장. 가득 차면 오래된 것부터 덮어씀)에 쓰며 `dmesg`로 읽습니다. 사용자 프로그램의 `printf()`에 해당합니다. `pr_fmt`를 헤더보다 먼저 정의하면 모든 `pr_*()` 출력 앞에 모듈 이름이 붙습니다.
- `MODULE_LICENSE("GPL")`: `.ko`의 `.modinfo` 영역에 들어가며, GPL 전용 커널 함수 사용과 taint(커널이 "검증되지 않은 코드가 들어왔다"고 스스로 남기는 표시) 여부에 영향을 줍니다.

### 모듈 파라미터

모듈을 다시 빌드하지 않고 로드할 때 값을 바꾸는 방법입니다. 프로그램의 명령줄 인자와 비슷합니다. `module_param(변수, 타입, 권한)`으로 전역 변수를 등록하면 `insmod hello.ko count=3`처럼 인자로 값을 넘길 수 있고, 커널이 init을 부르기 전에 변수에 값을 넣습니다.

- 권한이 0이 아니면 `/sys/module/<모듈>/parameters/<이름>` 파일이 생깁니다. `0444`는 읽기만, `0644`는 root가 로드 후에도 값을 바꿀 수 있습니다. 바꿔도 init은 다시 불리지 않으므로, 새 값은 그 변수를 나중에 읽는 코드에만 반영됩니다.
- `MODULE_PARM_DESC`는 `modinfo`의 `parm:` 줄에 설명을 남깁니다.
- 값의 범위는 커널이 검사하지 않으므로 init에서 직접 검사합니다. init이 음수 오류(`-EINVAL`)를 반환하면 로드가 실패하고 모듈은 메모리에 남지 않습니다.

#### 권한 숫자 0644 읽는 법

`0644`의 맨 앞 `0`은 8진수 표시이고, 나머지 세 자리는 소유자(root)·그룹·기타 사용자의 권한입니다. 각 자리는 읽기 4 + 쓰기 2 + 실행 1의 합입니다. `6` = 읽기+쓰기, `4` = 읽기만입니다.

#### 바꾼 값은 init을 다시 부르지 않는다

sysfs에서 값을 바꾸면 "변수 값"만 바뀝니다. init에서 이미 그 값으로 한 일(예: 인사를 3번 출력)은 다시 실행되지 않습니다. 실습에서 `count`를 5로 바꾼 뒤 `rmmod`의 exit 로그에 `count=5`가 나온 것은, exit이 그 변수를 **나중에 읽었기** 때문입니다.

### Kbuild로 빌드하는 이유

![Makefile이 두 번 읽히는 이유](assets/1-kbuild-twopass.svg)

#### gcc로 직접 빌드하지 않는 이유

모듈은 커널과 같은 컴파일 옵션과 vermagic, 함수별 CRC 정보가 필요합니다. 이 정보를 정확히 아는 것은 커널 빌드 시스템(Kbuild)뿐이므로 빌드를 Kbuild에 맡깁니다.

#### Makefile이 두 번 읽히는 순서

1. 사람이 모듈 폴더에서 `make`를 입력합니다. 이때 Makefile을 처음 읽고 `all` 규칙을 실행합니다.
2. `all` 규칙은 `make -C <커널 build 디렉터리> M=<모듈 디렉터리> modules`를 부릅니다. `-C`는 "그 폴더로 가서 make를 실행하라", `M=`은 "빌드할 모듈은 이 폴더에 있다"는 뜻입니다.
3. Kbuild가 `M=` 폴더의 Makefile을 **다시** 읽습니다. 이번에는 `obj-m := hello.o` 줄만 사용해 "hello.o를 모듈로 만들라"는 정보를 얻습니다.
4. 커널과 같은 옵션으로 컴파일하고, vermagic과 CRC 정보를 넣어 `hello.ko`를 만듭니다.

그래서 Makefile 안에 "사람이 make할 때 쓰는 부분"과 "Kbuild가 읽는 부분"이 함께 들어 있습니다.

### 빌드·로드 결과에서 읽은 것

- `vermagic: 6.18.50+rpt-rpi-2712 SMP preempt mod_unload modversions aarch64`: 실행 중인 커널 버전과 같아야 로드됩니다. `mod_unload`는 언로드 지원, `modversions`는 커널 함수별 버전 검사(CRC) 사용을 뜻합니다. `SMP`는 여러 CPU 코어 지원, `preempt`는 커널 코드 실행 중에도 다른 작업으로 전환될 수 있는 설정, `aarch64`는 64비트 ARM입니다.
- `lsmod`의 크기 49152바이트는 16KiB 페이지 3개입니다. 페이지는 커널이 메모리를 나눠 관리하는 최소 단위입니다. Pi 5용 `rpi-2712` 커널은 16KiB 페이지를 쓰므로 작은 모듈도 페이지 단위로 메모리를 차지합니다.
- `loading out-of-tree module taints kernel`: 커널 소스 트리 밖에서 빌드한 모듈을 처음 로드할 때 남는 표시입니다. 커널에 taint 플래그 `O`가 붙지만 동작에는 영향이 없습니다. 서명 관련 메시지는 나오지 않았습니다.
- 이미 제거한 모듈을 다시 `rmmod`하면 `Module hello is not currently loaded` 오류가 납니다. 제거가 완료되었다는 확인이 됩니다.

### 빌드 실패와 버전 불일치

![빌드에서 로드까지 세 번의 검사](assets/1-build-checks.svg)

모듈은 빌드와 로드 사이에 세 번 검사를 받습니다. 오류 메시지를 보면 어느 단계에서 막혔는지 알 수 있습니다.

```
hello.c ─(gcc: C 문법)→ hello.o ─(modpost: 커널 규칙)→ hello.ko ─(insmod: 커널이 vermagic·CRC 비교)→ 로드
```

- **gcc**: C 언어 문법을 검사하고 기계어 조각(`hello.o`)을 만듭니다.
- **modpost**: Kbuild의 후처리 도구입니다. 라이선스 표시, 사용한 커널 함수가 실제로 있는지 같은 **커널 규칙**을 검사하고 `.ko`를 완성합니다.
- **insmod**: 커널이 직접 이 `.ko`가 자기와 맞는지 검사합니다.

| 단계 | 대표 오류 | 원인과 해결 |
| --- | --- | --- |
| Kbuild 진입 | `.../build: 그런 파일이나 디렉터리가 없습니다` | 대상 커널의 헤더가 없습니다. `uname -r`에 맞는 헤더 패키지를 설치합니다. |
| modpost | `ERROR: modpost: missing MODULE_LICENSE() in hello.o` | C 컴파일은 통과했지만 커널 규칙을 어겼습니다. 라이선스가 없으면 GPL 전용 함수 사용 여부를 판단할 수 없어 오류로 처리합니다. |
| 로드 | `Invalid module format` + 커널 로그 `version magic '...' should be '...'` | 다른 커널(또는 다른 설정)용으로 빌드된 모듈입니다. 대상 커널의 헤더로 다시 빌드합니다. |

#### vermagic과 modversions

vermagic은 모듈이 어떤 커널용인지 적은 문자열입니다. `CONFIG_MODVERSIONS=y`인 커널은 vermagic을 비교할 때 맨 앞의 버전 숫자를 건너뛰고 뒤쪽 기능 표시(`SMP preempt mod_unload ...`)만 비교합니다. 대신 모듈이 쓰는 커널 함수마다 기록된 CRC(함수 인자·구조체 형태로 계산한 검사값)를 비교합니다. 즉 실제 판단 기준은 "버전 숫자가 같은가"가 아니라 "쓰는 함수의 형태가 같은가"입니다.

그래서 버전 숫자만 다른 `.ko`가 로드되었다고 해서 다른 커널용 `.ko`를 써도 된다는 뜻은 아닙니다. CRC가 잡지 못하는 차이(설정, 동작 의미)도 있으므로, 대상 커널에 맞춰 다시 빌드한다는 원칙은 그대로입니다. 이 원칙은 Phase 4.2에서 Pi OS용 드라이버를 AOSP 커널로 옮길 때 그대로 적용됩니다.

## 구현 내용

### 1.1 Hello Kernel Module (기본형)

`kernel/phase1/hello/hello.c`와 `Makefile`. 로드·언로드 시 `hello: loaded`/`hello: unloaded`를 커널 로그에 남깁니다. 저장소에서 작성해 `scripts/sync-to-pi.ps1`로 Pi의 `~/Projects/EnviroBot/kernel/phase1/hello/`에 복사하고 Pi에서 빌드합니다.

```
Windows (저장소에서 작성) ── sync-to-pi.ps1 (tar → scp → 풀기) ──▶ Pi (make → insmod → dmesg → rmmod)
```

경고 없이 `hello.ko` 빌드, `modinfo`의 license·vermagic 확인, `insmod` 후 `lsmod`와 `dmesg`에서 로드 확인, `rmmod` 후 `dmesg`에서 언로드 확인.

### 1.1 Hello Kernel Module (모듈 파라미터)

`name`(문자열, `0444`)과 `count`(정수 1~5, `0644`)를 추가했습니다. init은 `count`가 범위를 벗어나면 `-EINVAL`로 로드를 거부하고, 아니면 인사를 `count`번 남깁니다. exit은 언로드 시점의 `name`·`count`를 남겨 sysfs로 바꾼 값을 확인합니다.

- `insmod hello.ko name=Pi count=3` → `hello, Pi (1/3)`~`(3/3)` 세 줄, sysfs에서 `Pi`, `3`.
- `echo 5 | sudo tee .../count` 후 sysfs 값 `5`, `rmmod` 때 `unloaded (name=Pi, count=5)`. 로드 후 바꾼 값이 변수에 반영되고 init은 다시 불리지 않음을 확인했습니다.
- `insmod hello.ko count=9` → `insmod: ERROR: could not insert module hello.ko: Invalid parameters`, 커널 로그 `count must be 1-5, got 9`. init의 `-EINVAL`이 사용자 공간에 `Invalid parameters`(EINVAL의 문자열)로 전달됩니다.
- 커널 로그는 `sudo dmesg` 대신 `journalctl -k -b`로도 읽을 수 있습니다(`-k` 커널 메시지만, `-b` 이번 부팅만).

#### 오류가 사용자에게 전달되는 경로

커널 코드는 오류를 음수(`-EINVAL` = -22)로 반환하고, 시스템 콜이 이를 사용자 공간에 넘기면 libc가 `errno = EINVAL`로 바꿔 둡니다. `insmod` 같은 프로그램은 그 errno를 사람이 읽을 문자열로 바꿔 출력합니다. Phase 2의 드라이버 오류도 같은 경로로 전달됩니다.

### 1.1 빌드 실패와 버전 불일치 재현

원본 소스는 건드리지 않고 `/tmp`의 복사본으로 실패를 만들었습니다.

1. `make KDIR=/lib/modules/6.18.49+rpt-rpi-2712/build` → `... build: 그런 파일이나 디렉터리가 없습니다. 멈춤.`
2. `MODULE_LICENSE` 줄을 지운 복사본(`/tmp/hello-nolicense`) 빌드 → `ERROR: modpost: missing MODULE_LICENSE() in hello.o`
3. `hello.ko` 복사본의 vermagic을 같은 길이로 바꿔 로드
   - `preempt`→`preemqt`(`/tmp/hello-flag.ko`): `Invalid module format`, 커널 로그 `version magic '... SMP preemqt ...' should be '... SMP preempt ...'`. 거부됨.
   - `6.18.50`→`6.18.49`(`/tmp/hello-ver.ko`): 오류 없이 로드되어 `lsmod`에 나타나고 `hello, EnviroBot (1/1)` 출력. `CONFIG_MODVERSIONS=y`에서 버전 숫자는 비교하지 않는다는 예측과 일치합니다.

## 결정과 주의점

- Phase 1~3의 모듈은 Pi에서 직접 빌드합니다. 실행 중인 커널과 헤더, 컴파일러 버전을 맞추기 가장 쉬운 방법이기 때문입니다.
- 확인한 환경: 커널 `6.18.50+rpt-rpi-2712`, 헤더 `linux-headers-rpi-2712` 1:6.18.50-1+rpt1, 커널 빌드 컴파일러 `aarch64-linux-gnu-gcc-14` 14.2.0 (Debian 14.2.0-19), Pi의 gcc 14.2.0 (Debian 14.2.0-19), `CONFIG_MODULES=y`, `CONFIG_MODULE_UNLOAD=y`.
- `apt upgrade`로 커널이 갱신되면 재부팅 후 버전이 바뀌므로, 헤더 패키지 버전이 새 커널과 일치하는지 다시 확인하고 모듈을 재빌드합니다.

## 사용한 명령어

### 커널과 빌드 환경 확인

| 명령 | 하는 일 |
| --- | --- |
| `uname -r` | 실행 중인 커널 버전(release)을 출력합니다. 예: `6.18.50+rpt-rpi-2712` |
| `cat /proc/version` | 커널 버전과 커널을 빌드한 컴파일러를 출력합니다. `/proc`은 커널이 만들어 보여 주는 가상 파일입니다. |
| `ls -l /lib/modules/$(uname -r)/build` | 현재 커널용 헤더 위치를 가리키는 링크를 확인합니다. `$(...)`는 안의 명령 결과로 바뀝니다. |
| `grep CONFIG_MODULES /boot/config-$(uname -r)` | 커널 설정에서 모듈 지원 여부를 찾습니다. `=y`면 켜져 있습니다. |
| `dpkg-query -W linux-headers-$(uname -r)` | 설치된 헤더 패키지의 버전을 출력합니다. 커널 버전과 같아야 합니다. |
| `gcc --version`, `make --version` | 컴파일러와 make의 버전을 확인합니다. |

### 시스템 콜 관찰

| 명령 | 하는 일 |
| --- | --- |
| `strace cat /etc/hostname` | 프로그램이 부르는 시스템 콜을 인자·반환값과 함께 한 줄씩 출력합니다. |

### 모듈 빌드

| 명령 | 하는 일 |
| --- | --- |
| `make` | Makefile의 `all` 규칙을 실행해 Kbuild로 `hello.ko`를 만듭니다. |
| `make clean` | 빌드 결과물(`.o`, `.ko` 등)을 지웁니다. |
| `modinfo hello.ko` | `.ko` 안의 정보(license, vermagic, parm 등)를 출력합니다. 로드하지 않고 파일만 읽습니다. |
| `modinfo -F vermagic hello.ko` | 여러 항목 중 vermagic 값만 출력합니다(`-F`는 field). |
| `make KDIR=<경로>` | Makefile의 `KDIR ?=` 기본값 대신 지정한 커널 헤더 경로로 빌드합니다. |
| `make -C <폴더>` | 그 폴더로 이동한 것처럼 make를 실행합니다. |

### 모듈 로드와 제거

| 명령 | 하는 일 | 되돌리기 |
| --- | --- | --- |
| `sudo insmod hello.ko` | 모듈을 커널에 올리고 init을 실행합니다. | `sudo rmmod hello` |
| `sudo insmod hello.ko name=Pi count=3` | 파라미터 값을 넘기며 로드합니다. | `sudo rmmod hello` |
| `sudo rmmod hello` | exit을 실행하고 모듈을 내립니다. `.ko`가 아닌 모듈 이름을 씁니다. | 다시 `insmod` |
| `lsmod \| grep hello` | 로드된 모듈 목록에서 hello를 찾습니다. 크기와 사용 횟수가 나옵니다. | — |

### 모듈 파라미터 (sysfs)

| 명령 | 하는 일 |
| --- | --- |
| `cat /sys/module/hello/parameters/count` | 현재 파라미터 값을 읽습니다. `/sys`는 커널 객체를 파일로 보여 주는 가상 파일시스템입니다. |
| `echo 5 \| sudo tee /sys/module/hello/parameters/count` | 로드된 모듈의 파라미터 값을 바꿉니다. `sudo echo 5 > 파일`은 `>`가 일반 사용자 권한으로 처리되어 실패하므로, root로 파일에 쓰는 `tee`를 씁니다. |

### 커널 로그 읽기

| 명령 | 하는 일 |
| --- | --- |
| `sudo dmesg` | 커널 로그 링 버퍼 전체를 출력합니다. `pr_info()` 출력이 여기에 남습니다. 이 Pi는 `/proc/sys/kernel/dmesg_restrict`가 `0`이라 `sudo` 없이도 읽힙니다(`1`이면 root만 읽을 수 있음). |
| `sudo dmesg \| tail -8` | 그중 마지막 8줄만 봅니다. 방금 실행한 모듈의 로그는 맨 끝에 있습니다. |
| `sudo dmesg \| grep hello` | `hello`가 들어간 줄만 봅니다. |
| `sudo dmesg -w` | 새 로그가 생길 때마다 계속 출력합니다. `Ctrl+C`로 끝냅니다. |
| `journalctl -k -b` | systemd 로그에서 커널 메시지만(`-k`), 이번 부팅분만(`-b`) 봅니다. 링 버퍼가 덮어써져도 디스크에 남은 기록을 볼 수 있습니다. |
