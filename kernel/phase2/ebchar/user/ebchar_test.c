// SPDX-License-Identifier: GPL-2.0
/**
 * ebchar read/write 계약을 사용자 공간에서 확인한다
 * 빌드: gcc -Wall -Wextra -o ebchar_test ebchar_test.c
 * 실행: sudo ./ebchar_test (노드 권한이 root 전용이다)
 */

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#define DEV      "/dev/ebchar0"
#define BUF_SIZE 256   /* 드라이버의 EBCHAR_BUF_SIZE와 같아야 한다 */

static int failures;

/* 반환값과(실패면) errno가 기대와 같은지 한 줄로 보여 준다 */
static void check(const char *what, ssize_t got, ssize_t want, int want_err) {
    int err = errno;   /* printf가 errno를 바꾸기 전에 잡아 둔다 */
    int ok = got == want && (want >= 0 || err == want_err);

    printf("[%s] %s: ret=%zd", ok ? " OK " : "FAIL", what, got);
    if (got < 0)
        printf(" (%s)", strerror(err));
    putchar('\n');
    failures += !ok;
}

static int open_or_die(int flags) {
    int fd = open(DEV, flags);

    if (fd < 0) {
        perror("open " DEV);
        _exit(2);
    }
    return fd;
}

int main(void) {
    char buf[64];
    char big[BUF_SIZE + 44];
    int wfd, rfd;
    ssize_t n;

    /* 1. O_TRUNC로 비우고 쓴다 */
    wfd = open_or_die(O_WRONLY | O_TRUNC);
    n = write(wfd, "hello", 5);
    check("write \"hello\"", n, 5, 0);

    /* 2. 새로 연 rfd는 자기 f_pos(0)부터 읽는다. wfd의 위치(5)와 별개다 */
    rfd = open_or_die(O_RDONLY);
    n = read(rfd, buf, sizeof(buf));
    check("read 5바이트", n, 5, 0);
    check("읽은 내용이 \"hello\"", memcmp(buf, "hello", 5) == 0, 1, 0);

    /* 3. 데이터 끝: 0 = EOF */
    n = read(rfd, buf, sizeof(buf));
    check("read 끝에서 EOF", n, 0, 0);
    close(rfd);
    close(wfd);

    /* 4. 버퍼보다 긴 쓰기: 들어갈 만큼만 받고(부분 쓰기), 다음 쓰기는 ENOSPC */
    memset(big, 'a', sizeof(big));
    wfd = open_or_die(O_WRONLY | O_TRUNC);
    n = write(wfd, big, sizeof(big));
    check("write 300바이트 → 부분 쓰기", n, BUF_SIZE, 0);
    errno = 0;
    n = write(wfd, big + BUF_SIZE, sizeof(big) - BUF_SIZE);
    check("write 가득 찬 뒤", n, -1, ENOSPC);
    close(wfd);

    printf("%s (실패 %d개)\n", failures ? "FAIL" : "OK", failures);
    return failures ? 1 : 0;
}
