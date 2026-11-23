// SPDX-License-Identifier: GPL-2.0
/**
 * HDC1080 드라이버의 read() 계약을 사용자 공간에서 확인한다
 * 빌드: gcc -Wall -Wextra -o hdc1080_test hdc1080_test.c
 * 실행: sudo ./hdc1080_test [측정 횟수] (노드 권한이 root 전용이다)
 */

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "../envirobot_hdc1080.h"

#define DEV "/dev/" HDC1080_DEV_NAME

int main(int argc, char **argv) {
    int count = argc > 1 ? atoi(argv[1]) : 3;
    struct hdc1080_sample s;
    __u64 prev_ns = 0;
    char small[4];
    ssize_t n;
    int fd, i;

    fd = open(DEV, O_RDONLY);
    if (fd < 0) {
        perror("open " DEV);
        return 2;
    }

    /* 구조체보다 작은 버퍼는 거부되어야 한다 */
    n = read(fd, small, sizeof(small));
    if (n < 0 && errno == EINVAL)
        printf("[ OK ] 4바이트 read 거부 (%s)\n", strerror(errno));
    else
        printf("[FAIL] 4바이트 read: ret=%zd\n", n);

    for (i = 0; i < count; i++) {
        n = read(fd, &s, sizeof(s));
        if (n != (ssize_t)sizeof(s)) {
            printf("[FAIL] read: ret=%zd (%s)\n", n, n < 0 ? strerror(errno) : "short");
            close(fd);
            return 1;
        }
        /* 측정마다 시각이 늘어나야 같은 값을 다시 준 것이 아니다 */
        printf("temp=%8.3f C  rh=%7.3f %%  t=%llu.%09llu s%s\n",
               s.temp_mc / 1000.0, s.humidity_mpct / 1000.0,
               (unsigned long long)(s.timestamp_ns / 1000000000ULL),
               (unsigned long long)(s.timestamp_ns % 1000000000ULL),
               s.timestamp_ns > prev_ns ? "" : "  [FAIL] 시각이 늘지 않음");
        prev_ns = s.timestamp_ns;
        if (i + 1 < count)
            sleep(1);
    }

    close(fd);
    return 0;
}
