// SPDX-License-Identifier: GPL-2.0
/**
 * EnviroBot Phase 1.1 학습용 최소 커널 모듈
 * 로드•언로드 시점에 커널 로그를 남긴다
 */

/*
이 파일의 pr_*() 출력 앞에 모듈 이름을 붙인다. 헤더보다 먼저 정의해야 적용된다.
*/
#define pr_fmt(fmt) KBUILD_MODNAME ": " fmt

#include <linux/init.h>
#include <linux/module.h>
#include <linux/moduleparam.h>
#include <linux/printk.h>

/* 로드 때만 정한다(0444: sysfs에서 읽기만 가능) */
static char *name = "EnviroBot";
module_param(name, charp, 0444);
MODULE_PARM_DESC(name, "Name to greet (default: EnviroBot)");

/* 로드 후에도 root가 sysfs로 바꿀 수 있다(0644) */
static int count = 1;
module_param(count, int, 0644);
MODULE_PARM_DESC(count, "Number of greetings at load, 1-5 (default: 1)");

static int __init hello_init(void) {
    int i;

    /* 잘못된 값이면 로드 자체를 실패시킨다 */
    if (count < 1 || count > 5) {
        pr_err("count must be 1-5, got %d\n", count);
        return -EINVAL;
    }

    for (i = 1; i <= count; i++)
        pr_info("hello, %s (%d/%d)\n", name, i, count);
    return 0;
}

static void __exit hello_exit(void) {
    /* sysfs로 바꾼 값이 반영되는지 확인용 */
    pr_info("unloaded (name=%s, count=%d)\n", name, count);
}

module_init(hello_init);
module_exit(hello_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("msk");
MODULE_DESCRIPTION("EnviroBot Phase 1.1 hello module");
