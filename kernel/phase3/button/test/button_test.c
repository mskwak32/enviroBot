// SPDX-License-Identifier: GPL-2.0
/**
 * 버튼 드라이버의 read()/poll() 계약을 사용자 공간에서 확인한다
 * 빌드: gcc -Wall -Wextra -o button_test button_test.c
 * 실행: sudo ./button_test [이벤트 수] (노드 권한이 root 전용이다). 시작 후 버튼을 누르지 말고 기다렸다가 안내가 나오면 누른다
 */

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "../envirobot_button.h"

#define DEV "/dev/" ENVIROBOT_BUTTON_DEV_NAME
#define POLL_TIMEOUT_MS 10000

int main(int argc, char **argv) {
    int count = argc > 1 ? atoi(argv[1]) : 6;
    struct envirobot_button_event ev;
    struct pollfd pfd;
    __u64 prev_ns = 0;
    char small[4];
    ssize_t n;
    int fd, i, ret;

    /* O_NONBLOCK으로 열어, 비어 있을 때 기다리지 않고 EAGAIN을 받는지 본다 */
    fd = open(DEV, O_RDONLY | O_NONBLOCK);
    if (fd < 0) {
        perror("open " DEV);
        return 2;
    }

    n = read(fd, small, sizeof(small));
    if (n < 0 && errno == EINVAL)
        printf("[ OK ] 4바이트 read 거부 (%s)\n", strerror(errno));
    else
        printf("[FAIL] 4바이트 read: ret=%zd\n", n);

    n = read(fd, &ev, sizeof(ev));
    if (n < 0 && errno == EAGAIN)
        printf("[ OK ] 이벤트가 없을 때 O_NONBLOCK read는 바로 EAGAIN\n");
    else
        printf("[FAIL] 빈 큐 O_NONBLOCK read: ret=%zd (누르지 않은 상태로 시작했는지 확인)\n", n);

    /* poll로 기다린 뒤 읽는 경로. 위에서 O_NONBLOCK이었으므로 블로킹 모드로 되돌린다 */
    fcntl(fd, F_SETFL, 0);
    printf("버튼을 %d번 누르고 떼세요 (이벤트 %d개, 이벤트마다 %d초 제한)\n",
           (count + 1) / 2, count, POLL_TIMEOUT_MS / 1000);

    for (i = 0; i < count; i++) {
        pfd.fd = fd;
        pfd.events = POLLIN;
        ret = poll(&pfd, 1, POLL_TIMEOUT_MS);
        if (ret == 0) {
            printf("[FAIL] %d초 동안 이벤트 없음\n", POLL_TIMEOUT_MS / 1000);
            break;
        }
        if (ret < 0) {
            perror("poll");
            break;
        }

        n = read(fd, &ev, sizeof(ev));
        if (n != (ssize_t)sizeof(ev)) {
            printf("[FAIL] read: ret=%zd (%s)\n", n, n < 0 ? strerror(errno) : "short");
            break;
        }
        printf("%-8s t=%llu.%06llu s",
               ev.pressed ? "pressed" : "released",
               (unsigned long long)(ev.timestamp_ns / 1000000000ULL),
               (unsigned long long)(ev.timestamp_ns % 1000000000ULL / 1000));
        if (prev_ns)
            printf("  (+%.1f ms)", (ev.timestamp_ns - prev_ns) / 1e6);
        printf("\n");
        prev_ns = ev.timestamp_ns;
    }

    close(fd);
    return i == count ? 0 : 1;
}
