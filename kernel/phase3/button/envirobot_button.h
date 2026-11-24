/* SPDX-License-Identifier: GPL-2.0 WITH Linux-syscall-note */
/**
 * EnviroBot 버튼 드라이버와 사용자 공간이 함께 쓰는 이벤트 형식
 * read() 한 번에 이벤트 하나(16바이트)를 돌려준다
 */
#ifndef ENVIROBOT_BUTTON_H
#define ENVIROBOT_BUTTON_H

#include <linux/types.h>

#define ENVIROBOT_BUTTON_DEV_NAME "envirobot_button"

struct envirobot_button_event {
    __u32 pressed;       /* 1 누름, 0 뗌 */
    __u32 reserved;      /* 0. 시각을 8바이트 경계에 두기 위한 자리 */
    __u64 timestamp_ns;  /* 드라이버가 상태 변화를 확정한 CLOCK_BOOTTIME 시각 */
};

#endif
