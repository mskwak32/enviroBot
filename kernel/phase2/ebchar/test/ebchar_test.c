// SPDX-License-Identifier: GPL-2.0
/**
 * ebchar read/write/ioctl 계약을 사용자 공간에서 확인한다
 * 빌드: gcc -Wall -Wextra -o ebchar_test ebchar_test.c
 * 실행: sudo ./ebchar_test (노드 권한이 root 전용이다)
 */

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include "../ebchar_ioctl.h"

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
    int wfd, rfd, fd;
    ssize_t n;
    __u32 len;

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

    /* 5. ioctl로 길이 조회: 4번에서 가득 채웠으므로 256 */
    fd = open_or_die(O_RDWR);
    n = ioctl(fd, EBCHAR_IOC_GET_LEN, &len);
    check("ioctl GET_LEN", n, 0, 0);
    check("길이가 256", len, BUF_SIZE, 0);

    /* 6. 앞의 3바이트만 남기면 read도 3바이트만 돌려준다 */
    len = 3;
    n = ioctl(fd, EBCHAR_IOC_SET_LEN, &len);
    check("ioctl SET_LEN 3", n, 0, 0);
    rfd = open_or_die(O_RDONLY);
    n = read(rfd, buf, sizeof(buf));
    check("read → 3바이트", n, 3, 0);
    close(rfd);

    /* 7. 계약을 벗어난 요청: 늘리기는 EINVAL, 없는 명령은 ENOTTY */
    len = 100;
    errno = 0;
    n = ioctl(fd, EBCHAR_IOC_SET_LEN, &len);
    check("ioctl SET_LEN 100 (늘리기)", n, -1, EINVAL);
    errno = 0;
    n = ioctl(fd, _IO(EBCHAR_IOC_MAGIC, 99));
    check("ioctl 없는 명령", n, -1, ENOTTY);

    /* 8. 비우기 */
    n = ioctl(fd, EBCHAR_IOC_CLEAR);
    check("ioctl CLEAR", n, 0, 0);
    ioctl(fd, EBCHAR_IOC_GET_LEN, &len);
    check("비운 뒤 길이가 0", len, 0, 0);
    close(fd);

    printf("%s (실패 %d개)\n", failures ? "FAIL" : "OK", failures);
    return failures ? 1 : 0;
}
