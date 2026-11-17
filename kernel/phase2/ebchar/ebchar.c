// SPDX-License-Identifier: GPL-2.0
/**
 * EnviroBot Phase 2.1 학습용 문자 장치 드라이버
 * 장치 번호 할당, cdev 등록, /dev 노드 자동 생성, open/release 로그
 */

#define pr_fmt(fmt) KBUILD_MODNAME ": " fmt

#include <linux/cdev.h>
#include <linux/device.h>
#include <linux/fs.h>
#include <linux/init.h>
#include <linux/module.h>
#include <linux/printk.h>

#define EBCHAR_NAME "ebchar"

static dev_t ebchar_devt;
static struct cdev ebchar_cdev;
static struct class *ebchar_class;

static int ebchar_open(struct inode *inode, struct file *file) {
    /* 같은 노드면 번호는 같고, file 주소는 open마다 다르다 */
    pr_info("open: dev=%u:%u file=%p\n", imajor(inode), iminor(inode), file);
    return 0;
}

static int ebchar_release(struct inode *inode, struct file *file) {
    /* close 호출마다가 아니라 struct file의 마지막 참조가 사라질 때 불린다 */
    pr_info("release: file=%p\n", file);
    return 0;
}

/* read/write는 아직 없다. VFS가 -EINVAL로 거절한다 */
static const struct file_operations ebchar_fops = {
    .owner   = THIS_MODULE,
    .open    = ebchar_open,
    .release = ebchar_release,
};

static int __init ebchar_init(void) {
    struct device *dev;
    int ret;

    /* 비어 있는 major를 받아 minor 0부터 1개를 예약한다 */
    ret = alloc_chrdev_region(&ebchar_devt, 0, 1, EBCHAR_NAME);
    if (ret) {
        pr_err("alloc_chrdev_region failed: %d\n", ret);
        return ret;
    }

    cdev_init(&ebchar_cdev, &ebchar_fops);
    ebchar_cdev.owner = THIS_MODULE;
    /* 이 호출 직후부터 open이 드라이버에 도착할 수 있다 */
    ret = cdev_add(&ebchar_cdev, ebchar_devt, 1);
    if (ret) {
        pr_err("cdev_add failed: %d\n", ret);
        goto err_region;
    }

    ebchar_class = class_create(EBCHAR_NAME);
    if (IS_ERR(ebchar_class)) {
        ret = PTR_ERR(ebchar_class);
        pr_err("class_create failed: %d\n", ret);
        goto err_cdev;
    }

    /* uevent를 받은 udev가 /dev/ebchar0을 만든다 */
    dev = device_create(ebchar_class, NULL, ebchar_devt, NULL,
                        EBCHAR_NAME "%d", 0);
    if (IS_ERR(dev)) {
        ret = PTR_ERR(dev);
        pr_err("device_create failed: %d\n", ret);
        goto err_class;
    }

    pr_info("registered %u:%u\n", MAJOR(ebchar_devt), MINOR(ebchar_devt));
    return 0;

/* 성공한 단계만 역순으로 되돌린다 */
err_class:
    class_destroy(ebchar_class);
err_cdev:
    cdev_del(&ebchar_cdev);
err_region:
    unregister_chrdev_region(ebchar_devt, 1);
    return ret;
}

static void __exit ebchar_exit(void) {
    /* init의 역순. 노드를 먼저 없애 새 open을 막는다 */
    device_destroy(ebchar_class, ebchar_devt);
    class_destroy(ebchar_class);
    cdev_del(&ebchar_cdev);
    unregister_chrdev_region(ebchar_devt, 1);
    pr_info("unregistered\n");
}

module_init(ebchar_init);
module_exit(ebchar_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("msk");
MODULE_DESCRIPTION("EnviroBot Phase 2.1 character device");
