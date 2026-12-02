// SPDX-License-Identifier: GPL-2.0
/**
 * 서보 드라이버의 ioctl 계약을 사용자 공간에서 확인한다
 * 빌드: gcc -Wall -Wextra -o servo_test servo_test.c
 * 실행(노드가 root 전용이다):
 *   sudo ./servo_test check              잘못된 요청이 거부되는지 본다. 서보를 움직이지 않는다
 *   sudo ./servo_test state              두 축 상태를 출력한다
 *   sudo ./servo_test set <pitch|yaw> <us>  목표를 바꾸고 도착할 때까지 current를 출력한다
 *   sudo ./servo_test stop | release
 */

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>

#include "../envirobot_servo.h"

#define DEV "/dev/" ENVIROBOT_SERVO_DEV_NAME
#define WATCH_INTERVAL_MS 100
#define WATCH_TIMEOUT_MS  10000

static const char *axis_name[ENVIROBOT_SERVO_NUM_AXES] = { "pitch", "yaw" };

static int get_state(int fd, struct envirobot_servo_state *st) {
    if (ioctl(fd, ENVIROBOT_SERVO_GET_STATE, st) < 0) {
        perror("GET_STATE");
        return -1;
    }
    return 0;
}

static void print_state(const struct envirobot_servo_state *st) {
    for (int i = 0; i < ENVIROBOT_SERVO_NUM_AXES; i++) {
        const struct envirobot_servo_axis_state *a = &st->axis[i];

        printf("%-5s %s current=%u target=%u range=%u-%u neutral=%u\n",
               axis_name[i], a->enabled ? "on " : "off",
               a->current_us, a->target_us, a->min_us, a->max_us, a->neutral_us);
    }
}

/* 기대한 errno로 실패하면 OK. 성공하거나 다른 errno면 FAIL */
static int expect_errno(const char *what, int ret, int want) {
    if (ret < 0 && errno == want) {
        printf("[ OK ] %s → %s\n", what, strerror(errno));
        return 0;
    }
    printf("[FAIL] %s → ret=%d %s\n", what, ret, ret < 0 ? strerror(errno) : "(성공)");
    return 1;
}

static int cmd_check(int fd) {
    struct envirobot_servo_state st;
    struct envirobot_servo_target t;
    int fail = 0;

    if (get_state(fd, &st))
        return 1;
    print_state(&st);

    t.axis = ENVIROBOT_SERVO_NUM_AXES;
    t.pulse_us = 1500;
    fail += expect_errno("없는 축 번호", ioctl(fd, ENVIROBOT_SERVO_SET_TARGET, &t), EINVAL);

    /* 범위 검사가 신호를 켜기 전에 일어나므로 서보는 움직이지 않는다 */
    t.axis = ENVIROBOT_SERVO_AXIS_PITCH;
    t.pulse_us = st.axis[t.axis].min_us - 1;
    fail += expect_errno("pitch min-1", ioctl(fd, ENVIROBOT_SERVO_SET_TARGET, &t), EINVAL);
    t.pulse_us = st.axis[t.axis].max_us + 1;
    fail += expect_errno("pitch max+1", ioctl(fd, ENVIROBOT_SERVO_SET_TARGET, &t), EINVAL);

    fail += expect_errno("모르는 ioctl 번호",
                         ioctl(fd, _IO(ENVIROBOT_SERVO_IOC_MAGIC, 0x7f)), ENOTTY);

    if (get_state(fd, &st))
        return 1;
    if (st.axis[0].enabled || st.axis[1].enabled) {
        printf("[FAIL] 거부된 요청 뒤에 신호가 켜졌다\n");
        fail++;
    } else {
        printf("[ OK ] 거부된 요청 뒤에도 두 축 신호 꺼짐\n");
    }
    return fail ? 1 : 0;
}

static double now_ms(void) {
    struct timespec ts;

    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1e3 + ts.tv_nsec / 1e6;
}

static int cmd_set(int fd, const char *axis, const char *us) {
    struct envirobot_servo_state st;
    struct envirobot_servo_target t;
    double start;

    if (!strcmp(axis, "pitch"))
        t.axis = ENVIROBOT_SERVO_AXIS_PITCH;
    else if (!strcmp(axis, "yaw"))
        t.axis = ENVIROBOT_SERVO_AXIS_YAW;
    else
        t.axis = (__u32)atoi(axis);
    t.pulse_us = (__u32)atoi(us);

    start = now_ms();
    if (ioctl(fd, ENVIROBOT_SERVO_SET_TARGET, &t) < 0) {
        perror("SET_TARGET");
        return 1;
    }

    /* 속도 제한 때문에 current가 target을 천천히 따라가는 것을 본다 */
    for (;;) {
        if (get_state(fd, &st))
            return 1;
        printf("%7.0f ms  current=%u target=%u\n", now_ms() - start,
               st.axis[t.axis].current_us, st.axis[t.axis].target_us);
        if (st.axis[t.axis].current_us == st.axis[t.axis].target_us)
            return 0;
        if (now_ms() - start > WATCH_TIMEOUT_MS) {
            printf("[FAIL] %d초 안에 도착하지 않음\n", WATCH_TIMEOUT_MS / 1000);
            return 1;
        }
        usleep(WATCH_INTERVAL_MS * 1000);
    }
}

int main(int argc, char **argv) {
    struct envirobot_servo_state st;
    int fd, ret = 2;

    if (argc < 2) {
        fprintf(stderr, "usage: %s check|state|set <pitch|yaw> <us>|stop|release\n", argv[0]);
        return 2;
    }

    fd = open(DEV, O_RDWR);
    if (fd < 0) {
        perror("open " DEV);
        return 2;
    }

    if (!strcmp(argv[1], "check")) {
        ret = cmd_check(fd);
    } else if (!strcmp(argv[1], "state")) {
        ret = get_state(fd, &st) ? 1 : (print_state(&st), 0);
    } else if (!strcmp(argv[1], "set") && argc == 4) {
        ret = cmd_set(fd, argv[2], argv[3]);
    } else if (!strcmp(argv[1], "stop")) {
        ret = ioctl(fd, ENVIROBOT_SERVO_STOP) < 0 ? (perror("STOP"), 1) : 0;
    } else if (!strcmp(argv[1], "release")) {
        ret = ioctl(fd, ENVIROBOT_SERVO_RELEASE) < 0 ? (perror("RELEASE"), 1) : 0;
    } else {
        fprintf(stderr, "unknown command\n");
    }

    close(fd);
    return ret;
}
