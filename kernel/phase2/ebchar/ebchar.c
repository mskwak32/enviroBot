// SPDX-License-Identifier: GPL-2.0
/**
 * EnviroBot Phase 2.1 학습용 문자 장치 드라이버
 * 장치 번호 할당, cdev 등록, /dev 노드 자동 생성
 * 커널 버퍼 하나를 read/write로 주고받고, ioctl로 길이를 조회·조정한다
 * 데이터 길이를 sysfs 속성(len)으로도 보여 준다
 */

#define pr_fmt(fmt) KBUILD_MODNAME ": " fmt

#include <linux/cdev.h>
#include <linux/device.h>
#include <linux/fs.h>
#include <linux/init.h>
#include <linux/minmax.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/printk.h>
#include <linux/uaccess.h>

#include "ebchar_ioctl.h"

#define EBCHAR_NAME     "ebchar"
#define EBCHAR_BUF_SIZE 256

static dev_t ebchar_devt;
static struct cdev ebchar_cdev;
static struct class *ebchar_class;

/* 모든 open이 같은 버퍼를 공유한다. 내용은 모듈이 내려갈 때까지 남는다 */
static char ebchar_buf[EBCHAR_BUF_SIZE];
static size_t ebchar_len;           /* 버퍼에서 유효한 데이터 길이 */
static DEFINE_MUTEX(ebchar_lock);   /* buf와 len을 함께 보호한다 */

static int ebchar_open(struct inode *inode, struct file *file) {
    /* 같은 노드면 번호는 같고, file 주소는 open마다 다르다 */
    pr_info("open: dev=%u:%u file=%p\n", imajor(inode), iminor(inode), file);

    /* 셸의 > 처럼 O_TRUNC로 쓰기용으로 열면 기존 내용을 비운다 */
    if ((file->f_flags & O_ACCMODE) != O_RDONLY && (file->f_flags & O_TRUNC)) {
        if (mutex_lock_interruptible(&ebchar_lock))
            return -ERESTARTSYS;
        ebchar_len = 0;
        mutex_unlock(&ebchar_lock);
    }
    return 0;
}

static ssize_t ebchar_read(struct file *file, char __user *ubuf,
                           size_t count, loff_t *ppos) {
    size_t req = count;
    ssize_t ret;

    if (mutex_lock_interruptible(&ebchar_lock))
        return -ERESTARTSYS;

    /* 데이터 끝이면 0을 돌려 EOF를 알린다. 이게 없으면 cat이 끝나지 않는다 */
    if (*ppos >= (loff_t)ebchar_len) {
        ret = 0;
        goto out;
    }

    count = min_t(size_t, count, ebchar_len - *ppos);
    /* 사용자 주소에 직접 쓰지 않는다. 주소가 잘못되면 복사만 실패한다 */
    if (copy_to_user(ubuf, ebchar_buf + *ppos, count)) {
        ret = -EFAULT;
        goto out;
    }
    *ppos += count;
    ret = count;
out:
    mutex_unlock(&ebchar_lock);
    pr_info("read: req=%zu pos=%lld ret=%zd\n", req, *ppos, ret);
    return ret;
}

static ssize_t ebchar_write(struct file *file, const char __user *ubuf,
                            size_t count, loff_t *ppos) {
    size_t req = count;
    ssize_t ret;

    if (mutex_lock_interruptible(&ebchar_lock))
        return -ERESTARTSYS;

    /* 셸의 >> 처럼 O_APPEND로 열었으면 데이터 끝에 이어 쓴다 */
    if (file->f_flags & O_APPEND)
        *ppos = ebchar_len;

    if (*ppos >= EBCHAR_BUF_SIZE) {
        ret = -ENOSPC;
        goto out;
    }

    /* 남은 공간만큼만 받는다(부분 쓰기). 나머지는 호출자가 다시 써야 한다 */
    count = min_t(size_t, count, EBCHAR_BUF_SIZE - *ppos);
    if (copy_from_user(ebchar_buf + *ppos, ubuf, count)) {
        ret = -EFAULT;
        goto out;
    }
    *ppos += count;
    if (*ppos > (loff_t)ebchar_len)
        ebchar_len = *ppos;
    ret = count;
out:
    mutex_unlock(&ebchar_lock);
    pr_info("write: req=%zu pos=%lld ret=%zd\n", req, *ppos, ret);
    return ret;
}

static int ebchar_release(struct inode *inode, struct file *file) {
    /* close 호출마다가 아니라 struct file의 마지막 참조가 사라질 때 불린다 */
    pr_info("release: file=%p\n", file);
    return 0;
}

static long ebchar_ioctl(struct file *file, unsigned int cmd, unsigned long arg) {
    /* arg는 명령에 따라 정수일 수도 있어 unsigned long으로 오고, 여기서는 사용자 주소로 쓴다 */
    void __user *uarg = (void __user *)arg;
    __u32 val;
    long ret = 0;

    /* 다른 장치용 명령이 잘못 들어오면 바로 거절한다 */
    if (_IOC_TYPE(cmd) != EBCHAR_IOC_MAGIC)
        return -ENOTTY;

    if (mutex_lock_interruptible(&ebchar_lock))
        return -ERESTARTSYS;

    switch (cmd) {
    case EBCHAR_IOC_CLEAR:
        ebchar_len = 0;
        break;
    case EBCHAR_IOC_GET_LEN:
        val = ebchar_len;
        if (copy_to_user(uarg, &val, sizeof(val)))
            ret = -EFAULT;
        break;
    case EBCHAR_IOC_SET_LEN:
        if (copy_from_user(&val, uarg, sizeof(val))) {
            ret = -EFAULT;
            break;
        }
        /* 늘리기를 허용하면 쓰지 않은 바이트가 데이터로 보이므로 줄이기만 허용한다 */
        if (val > ebchar_len) {
            ret = -EINVAL;
            break;
        }
        ebchar_len = val;
        break;
    default:
        /* 이 장치에 없는 명령 */
        ret = -ENOTTY;
    }

    mutex_unlock(&ebchar_lock);
    pr_info("ioctl: nr=%u ret=%ld\n", _IOC_NR(cmd), ret);
    return ret;
}

static const struct file_operations ebchar_fops = {
    .owner          = THIS_MODULE,
    .open           = ebchar_open,
    .release        = ebchar_release,
    .read           = ebchar_read,
    .write          = ebchar_write,
    .unlocked_ioctl = ebchar_ioctl,
};

/* sysfs의 /sys/class/ebchar/ebchar0/len을 읽을 때 불린다. 파일 하나에 값 하나를 텍스트로 쓴다 */
static ssize_t len_show(struct device *dev, struct device_attribute *attr, char *buf) {
    size_t len;

    if (mutex_lock_interruptible(&ebchar_lock))
        return -ERESTARTSYS;
    len = ebchar_len;
    mutex_unlock(&ebchar_lock);

    /* buf는 커널이 준비한 한 페이지라 copy_to_user가 필요 없다 */
    return sysfs_emit(buf, "%zu\n", len);
}
/* len_show를 읽기 전용(0444) 속성 dev_attr_len으로 묶는다 */
static DEVICE_ATTR_RO(len);

static struct attribute *ebchar_attrs[] = {
    &dev_attr_len.attr,
    NULL,
};
/* ebchar_attrs로 ebchar_groups를 만든다 */
ATTRIBUTE_GROUPS(ebchar);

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

    /*
    uevent를 받은 udev가 /dev/ebchar0을 만든다
    속성을 함께 넘겨, uevent가 나가기 전에 sysfs 파일이 준비되게 한다
    */
    dev = device_create_with_groups(ebchar_class, NULL, ebchar_devt, NULL,
                                    ebchar_groups, EBCHAR_NAME "%d", 0);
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
