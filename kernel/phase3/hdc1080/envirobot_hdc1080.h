/* SPDX-License-Identifier: GPL-2.0 WITH Linux-syscall-note */
/**
 * HDC1080 드라이버와 사용자 프로그램 사이의 read() 계약
 * read() 한 번 = 측정 한 번. 아래 구조체 하나를 돌려준다
 * 드라이버와 사용자 프로그램이 같은 파일을 include해 형식을 맞춘다
 */
#ifndef ENVIROBOT_HDC1080_H
#define ENVIROBOT_HDC1080_H

#include <linux/types.h>

/* /dev 아래 노드 이름 */
#define HDC1080_DEV_NAME "envirobot_hdc1080"

/*
 * 32비트·64비트 프로그램에서 배치가 같도록 고정 크기 타입만 쓰고,
 * 8바이트 필드를 8의 배수 위치에 둬 빈 칸(padding)이 생기지 않게 한다 (총 16바이트)
 */
struct hdc1080_sample {
    __s32 temp_mc;        /* 온도, 밀리 ℃ (27.464 ℃ → 27464) */
    __u32 humidity_mpct;  /* 상대습도, 밀리 %RH (61.804 %RH → 61804) */
    __u64 timestamp_ns;   /* 측정값을 받은 시각, CLOCK_BOOTTIME 기준 ns */
};

#endif
