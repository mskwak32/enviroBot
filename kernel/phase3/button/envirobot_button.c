// SPDX-License-Identifier: GPL-2.0
/**
 * EnviroBot 버튼 platform driver (Phase 3.2)
 * GPIO 에지 인터럽트 → 20 ms debounce 뒤 레벨 확인 → 이벤트 큐 → /dev/envirobot_button의 read()/poll()
 */

#include <linux/err.h>
#include <linux/fs.h>
#include <linux/gpio/consumer.h>
#include <linux/delay.h>
#include <linux/interrupt.h>
#include <linux/kfifo.h>
#include <linux/ktime.h>
#include <linux/miscdevice.h>
#include <linux/mod_devicetable.h>
#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/poll.h>
#include <linux/property.h>
#include <linux/spinlock.h>
#include <linux/uaccess.h>
#include <linux/wait.h>
#include <linux/workqueue.h>

#include "envirobot_button.h"

#define ENVIROBOT_BUTTON_DEBOUNCE_MS 20   /* DT에 debounce-interval이 없을 때 */
#define ENVIROBOT_BUTTON_QUEUE_LEN   16   /* kfifo 크기는 2의 거듭제곱이어야 한다 */

struct envirobot_button {
    struct device *dev;
    struct gpio_desc *gpio;
    u32 debounce_ms;
    int last;                       /* 마지막으로 보고한 레벨. work 함수만 바꾼다 */
    struct delayed_work work;
    DECLARE_KFIFO(events, struct envirobot_button_event, ENVIROBOT_BUTTON_QUEUE_LEN);
    spinlock_t lock;                /* events 보호 */
    wait_queue_head_t wait;         /* 이벤트를 기다리며 잠든 read()/poll() */
    struct miscdevice misc;
};

/* 인터럽트 문맥: 잠들 수 없으므로 예약만 하고 바로 끝낸다.
   이미 예약이 있으면 시간을 처음부터 다시 잰다 */
static irqreturn_t envirobot_button_irq(int irq, void *data) {
    struct envirobot_button *btn = data;

    mod_delayed_work(system_wq, &btn->work, msecs_to_jiffies(btn->debounce_ms));
    return IRQ_HANDLED;
}

/* 프로세스 문맥: 마지막 에지 뒤 debounce 시간 동안 조용했을 때 실행된다.
   에지 종류는 채터링 중에 틀릴 수 있어 지금 레벨로 판단한다 */
static void envirobot_button_work(struct work_struct *work) {
    struct envirobot_button *btn =
        container_of(to_delayed_work(work), struct envirobot_button, work);
    struct envirobot_button_event ev = { };
    int level;

    level = gpiod_get_value_cansleep(btn->gpio);
    if (level < 0) {
        dev_err_ratelimited(btn->dev, "button gpio read failed: %d\n", level);
        return;
    }
    /* 튀었다가 원래 레벨로 돌아온 경우는 변화가 아니다 */
    if (level == btn->last)
        return;
    btn->last = level;

    ev.pressed = level;
    ev.timestamp_ns = ktime_get_boottime_ns();

    spin_lock(&btn->lock);
    if (!kfifo_put(&btn->events, ev))
        dev_warn_ratelimited(btn->dev, "event queue full, dropped\n");
    spin_unlock(&btn->lock);

    wake_up_interruptible(&btn->wait);
}

static bool envirobot_button_has_event(struct envirobot_button *btn) {
    bool ret;

    spin_lock(&btn->lock);
    ret = !kfifo_is_empty(&btn->events);
    spin_unlock(&btn->lock);
    return ret;
}

static ssize_t envirobot_button_read(struct file *file, char __user *buf,
                                     size_t count, loff_t *ppos) {
    struct envirobot_button *btn =
        container_of(file->private_data, struct envirobot_button, misc);
    struct envirobot_button_event ev;
    int ret;

    if (count < sizeof(ev))
        return -EINVAL;

    for (;;) {
        spin_lock(&btn->lock);
        ret = kfifo_get(&btn->events, &ev);
        spin_unlock(&btn->lock);
        if (ret)
            break;

        if (file->f_flags & O_NONBLOCK)
            return -EAGAIN;
        /* 이벤트가 생길 때까지 잠든다. 신호(Ctrl+C)를 받으면 -ERESTARTSYS로 깬다 */
        ret = wait_event_interruptible(btn->wait, envirobot_button_has_event(btn));
        if (ret)
            return ret;
        /* 다른 reader가 먼저 가져갔을 수 있으므로 다시 꺼내 본다 */
    }

    /* copy_to_user는 잠들 수 있어 spinlock을 잡은 채 부르지 않는다 */
    if (copy_to_user(buf, &ev, sizeof(ev)))
        return -EFAULT;
    return sizeof(ev);
}

static __poll_t envirobot_button_poll(struct file *file, poll_table *pt) {
    struct envirobot_button *btn =
        container_of(file->private_data, struct envirobot_button, misc);

    /* 대기열에 등록만 하고 바로 돌아온다. 잠드는 것은 poll() 시스템 호출 쪽이다 */
    poll_wait(file, &btn->wait, pt);
    return envirobot_button_has_event(btn) ? EPOLLIN | EPOLLRDNORM : 0;
}

static const struct file_operations envirobot_button_fops = {
    .owner  = THIS_MODULE,
    .read   = envirobot_button_read,
    .poll   = envirobot_button_poll,
    .llseek = noop_llseek,
};

static void envirobot_button_cancel_work(void *data) {
    struct envirobot_button *btn = data;

    cancel_delayed_work_sync(&btn->work);
}

static int envirobot_button_probe(struct platform_device *pdev) {
    struct device *dev = &pdev->dev;
    struct envirobot_button *btn;
    int irq, ret;

    btn = devm_kzalloc(dev, sizeof(*btn), GFP_KERNEL);
    if (!btn)
        return -ENOMEM;
    btn->dev = dev;
    INIT_KFIFO(btn->events);
    spin_lock_init(&btn->lock);
    init_waitqueue_head(&btn->wait);
    INIT_DELAYED_WORK(&btn->work, envirobot_button_work);

    if (device_property_read_u32(dev, "debounce-interval", &btn->debounce_ms))
        btn->debounce_ms = ENVIROBOT_BUTTON_DEBOUNCE_MS;

    /* 액티브 로우·pull-up은 DT 플래그로 받는다. 그래서 여기서는 누름 = 1로만 다룬다 */
    btn->gpio = devm_gpiod_get(dev, "button", GPIOD_IN);
    if (IS_ERR(btn->gpio))
        return dev_err_probe(dev, PTR_ERR(btn->gpio), "button gpio get failed\n");

    /* 핀을 요청하며 pull이 pd에서 pu로 바뀌면 전압이 오르는 동안 Low로 읽힐 수 있다.
       부팅 후 첫 insmod에서 뗀 상태가 level=1로 읽혀, 안정될 시간을 둔 뒤 읽는다 */
    msleep(btn->debounce_ms);

    /* 시작 레벨을 기준으로 삼아, 이후 바뀔 때만 이벤트를 만든다 */
    btn->last = gpiod_get_value_cansleep(btn->gpio);
    if (btn->last < 0)
        return dev_err_probe(dev, btn->last, "button gpio read failed\n");

    irq = gpiod_to_irq(btn->gpio);
    if (irq < 0)
        return dev_err_probe(dev, irq, "gpio to irq failed\n");

    /* devm은 역순으로 푼다. IRQ보다 먼저 등록해 두면 IRQ를 반납한 뒤에 work를 취소하게 된다.
       반대 순서면 취소한 직후 들어온 인터럽트가 work를 다시 예약할 수 있다 */
    ret = devm_add_action_or_reset(dev, envirobot_button_cancel_work, btn);
    if (ret)
        return ret;

    /* 누름과 뗌을 모두 보아야 하므로 양쪽 에지를 요청한다 */
    ret = devm_request_irq(dev, irq, envirobot_button_irq,
                           IRQF_TRIGGER_RISING | IRQF_TRIGGER_FALLING,
                           dev_name(dev), btn);
    if (ret)
        return dev_err_probe(dev, ret, "request irq %d failed\n", irq);

    /* 노드를 만들면 바로 open될 수 있으므로 준비가 모두 끝난 뒤 마지막에 등록한다 */
    btn->misc.minor  = MISC_DYNAMIC_MINOR;
    btn->misc.name   = ENVIROBOT_BUTTON_DEV_NAME;
    btn->misc.fops   = &envirobot_button_fops;
    btn->misc.parent = dev;
    ret = misc_register(&btn->misc);
    if (ret)
        return dev_err_probe(dev, ret, "misc register failed\n");

    platform_set_drvdata(pdev, btn);
    dev_info(dev, "probed irq=%d debounce=%ums level=%d\n",
             irq, btn->debounce_ms, btn->last);
    return 0;
}

static void envirobot_button_remove(struct platform_device *pdev) {
    struct envirobot_button *btn = platform_get_drvdata(pdev);

    /* 노드부터 없앤다. 이후 devm이 IRQ 반납 → work 취소 → GPIO 반납 → 메모리 해제 순으로 푼다 */
    misc_deregister(&btn->misc);
    dev_info(&pdev->dev, "removed\n");
}

/* DT의 compatible과 비교하는 표. 마지막 빈 항목이 표의 끝 표시다 */
static const struct of_device_id envirobot_button_of_match[] = {
    { .compatible = "envirobot,button" },
    { }
};
MODULE_DEVICE_TABLE(of, envirobot_button_of_match);

static struct platform_driver envirobot_button_driver = {
    .driver = {
        .name           = "envirobot-button",
        .of_match_table = envirobot_button_of_match,
    },
    .probe  = envirobot_button_probe,
    .remove = envirobot_button_remove,
};
/* init에서 platform_driver_register(), exit에서 platform_driver_unregister()를 호출한다 */
module_platform_driver(envirobot_button_driver);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("EnviroBot");
MODULE_DESCRIPTION("EnviroBot button driver: GPIO IRQ, debounce, misc event device");
