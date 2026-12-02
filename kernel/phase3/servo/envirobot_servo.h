/* SPDX-License-Identifier: GPL-2.0 WITH Linux-syscall-note */
/**
 * EnviroBot 서보 드라이버와 사용자 공간이 함께 쓰는 ioctl 계약
 * 펄스 폭은 실제 시간(µs)이다. PCA9685 클럭 보정은 드라이버 안에서 한다
 */
#ifndef ENVIROBOT_SERVO_H
#define ENVIROBOT_SERVO_H

#include <linux/ioctl.h>
#include <linux/types.h>

#define ENVIROBOT_SERVO_DEV_NAME "envirobot_servo"

/* 축 번호. DT pwm-names의 순서와 같다 */
#define ENVIROBOT_SERVO_AXIS_PITCH 0
#define ENVIROBOT_SERVO_AXIS_YAW   1
#define ENVIROBOT_SERVO_NUM_AXES   2

/* 32비트·64비트 프로그램에서 배치가 같도록 __u32만 쓴다 */
struct envirobot_servo_target {
    __u32 axis;        /* ENVIROBOT_SERVO_AXIS_* */
    __u32 pulse_us;    /* 목표 펄스 폭. 축의 min_us~max_us 밖이면 EINVAL */
};

struct envirobot_servo_axis_state {
    __u32 current_us;  /* 지금 칩에 쓴 펄스 폭. 속도 제한 때문에 목표를 따라가는 중일 수 있다 */
    __u32 target_us;
    __u32 min_us;
    __u32 max_us;
    __u32 neutral_us;
    __u32 enabled;     /* 1 펄스 출력 중, 0 신호 꺼짐(서보 힘 빠짐) */
};

struct envirobot_servo_state {
    struct envirobot_servo_axis_state axis[ENVIROBOT_SERVO_NUM_AXES];
};

#define ENVIROBOT_SERVO_IOC_MAGIC 0xE5

/* 목표 변경. 신호가 꺼진 축은 먼저 중립으로 간 뒤 목표로 천천히 움직인다 */
#define ENVIROBOT_SERVO_SET_TARGET _IOW(ENVIROBOT_SERVO_IOC_MAGIC, 0, struct envirobot_servo_target)
/* 두 축을 현재 위치에 멈춘다. 펄스는 유지되어 서보가 자리를 지킨다 */
#define ENVIROBOT_SERVO_STOP       _IO(ENVIROBOT_SERVO_IOC_MAGIC, 1)
/* 두 축 신호를 끈다. 서보 힘이 빠진다 */
#define ENVIROBOT_SERVO_RELEASE    _IO(ENVIROBOT_SERVO_IOC_MAGIC, 2)
#define ENVIROBOT_SERVO_GET_STATE  _IOR(ENVIROBOT_SERVO_IOC_MAGIC, 3, struct envirobot_servo_state)

#endif
