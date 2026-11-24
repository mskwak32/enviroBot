# SPDX-License-Identifier: GPL-2.0

# Kbuild가 읽는 부분: envirobot_button.c를 모듈로 빌드한다.
obj-m := envirobot_button.o

# 직접 make를 실행할 때 쓰는 부분: 실행 중인 커널의 빌드 시스템에 위임한다.
KDIR ?= /lib/modules/$(shell uname -r)/build

all:
	$(MAKE) -C $(KDIR) M=$(CURDIR) modules

clean:
	$(MAKE) -C $(KDIR) M=$(CURDIR) clean
