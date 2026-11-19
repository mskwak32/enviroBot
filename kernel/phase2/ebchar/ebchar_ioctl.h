/* SPDX-License-Identifier: GPL-2.0 WITH Linux-syscall-note */
/**
 * ebchar ioctl 계약
 * 드라이버와 사용자 프로그램이 같은 파일을 include해 명령 번호를 맞춘다
 */
#ifndef EBCHAR_IOCTL_H
#define EBCHAR_IOCTL_H

#include <linux/ioctl.h>
#include <linux/types.h>

/* 이 장치의 명령임을 나타내는 번호. 학습용이라 공식 번호표에 등록하지 않았다 */
#define EBCHAR_IOC_MAGIC 0xEB

/* 데이터를 모두 비운다 */
#define EBCHAR_IOC_CLEAR   _IO(EBCHAR_IOC_MAGIC, 0)
/* 현재 데이터 길이를 사용자에게 돌려준다 */
#define EBCHAR_IOC_GET_LEN _IOR(EBCHAR_IOC_MAGIC, 1, __u32)
/* 앞의 N바이트만 남긴다. 현재 길이보다 크면 EINVAL */
#define EBCHAR_IOC_SET_LEN _IOW(EBCHAR_IOC_MAGIC, 2, __u32)

#endif
