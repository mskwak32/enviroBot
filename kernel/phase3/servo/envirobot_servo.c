// SPDX-License-Identifier: GPL-2.0
/**
 * EnviroBot 서보 platform driver (Phase 3.3)
 * DT pwms로 PCA9685 채널 두 개(pitch, yaw)를 받아 범위 검사 → 속도 제한 → 클럭 보정을 거쳐 펄스를 낸다
 * 사용자 입구는 /dev/envirobot_servo의 ioctl이고, 펄스 폭은 실제 시간(µs)으로 주고받는다
 */

#include <linux/err.h>
#include <linux/fs.h>
#include <linux/ktime.h>
#include <linux/math64.h>
#include <linux/minmax.h>
#include <linux/miscdevice.h>
#include <linux/mod_devicetable.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/platform_device.h>
#include <linux/property.h>
#include <linux/pwm.h>
#include <linux/uaccess.h>
#include <linux/workqueue.h>

#include "envirobot_servo.h"

/* pwm-pca9685가 계산에 쓰는 클럭(PCA9685_OSC_CLOCK_HZ). 요청값을 이 기준 시간으로 바꿔 넘긴다 */
#define SERVO_NOMINAL_OSC_HZ   25000000U
/* DT 오기 검사용. 실측 클럭이 25 MHz에서 ±20 % 넘게 벗어나면 잘못 적은 값으로 본다 */
#define SERVO_OSC_MIN_HZ       20000000U
#define SERVO_OSC_MAX_HZ       30000000U
#define SERVO_PERIOD_US        20000U
/* 무부하 시험에서 스톨 없이 움직인 범위. DT 제한값이 이 밖이면 probe를 거부한다 */
#define SERVO_ABS_MIN_US       600U
#define SERVO_ABS_MAX_US       2400U
#define SERVO_TICK_MS          20U
/* 작업이 크게 늦어져도 한 번에 이만큼의 시간분만 옮겨 서보가 튀지 않게 한다 */
#define SERVO_MAX_ELAPSED_NS   (4ULL * SERVO_TICK_MS * NSEC_PER_MSEC)
/* PRE_SCALE이 1 바뀔 때 달라지는 주기(4096 × 40 ns, 25 MHz 기준 시간) */
#define SERVO_PRESCALE_STEP_NS (4096ULL * 40)

/* DT pwm-names와 배열 순서가 축 번호(ENVIROBOT_SERVO_AXIS_*)다 */
static const char * const servo_axis_names[ENVIROBOT_SERVO_NUM_AXES] = { "pitch", "yaw" };

struct servo_axis {
    struct pwm_device *pwm;
    u32 min_us, max_us, neutral_us;
    u32 speed_us_per_s;     /* 최대 이동 속도 */
    u64 rem;                /* 1 µs가 안 되어 옮기지 못한 몫(10^-9 µs 단위). 다음 실행에 더한다 */
    u32 cur_us, target_us;
    bool enabled;           /* 펄스 출력 중. false면 신호 꺼짐(서보 힘 빠짐) */
};

struct envirobot_servo {
    struct device *dev;
    u32 osc_hz;             /* 실측 PCA9685 클럭 */
    u64 period_ns;          /* PWM 코어에 넘기는 주기(25 MHz 기준 시간) */
    struct servo_axis axis[ENVIROBOT_SERVO_NUM_AXES];
    struct mutex lock;      /* axis[]와 PWM 호출 보호. I2C 쓰기가 잠들 수 있어 spinlock은 못 쓴다 */
    struct delayed_work work;
    u64 last_ns;            /* 마지막으로 이동량을 계산한 시각(ktime_get_ns) */
    struct miscdevice misc;
};

/* 실제 시간을, pwm-pca9685가 25 MHz로 계산해도 실제 클럭에서 그 시간이 나오는 값으로 바꾼다 */
static u64 servo_to_nominal_ns(const struct envirobot_servo *s, u64 real_ns) {
    return div_u64(real_ns * s->osc_hz, SERVO_NOMINAL_OSC_HZ);
}

static int servo_apply_us(struct envirobot_servo *s, struct servo_axis *ax, u32 us) {
    struct pwm_state st;

    pwm_init_state(ax->pwm, &st);
    st.period = s->period_ns;
    st.duty_cycle = servo_to_nominal_ns(s, (u64)us * NSEC_PER_USEC);
    st.enabled = true;
    return pwm_apply_might_sleep(ax->pwm, &st);
}

/* pwm-pca9685는 꺼진 상태를 full OFF로 쓴다. PRE_SCALE은 건드리지 않는다 */
static int servo_disable(struct servo_axis *ax) {
    struct pwm_state st;

    pwm_init_state(ax->pwm, &st);
    st.enabled = false;
    return pwm_apply_might_sleep(ax->pwm, &st);
}

static bool servo_axis_moving(const struct servo_axis *ax) {
    return ax->enabled && ax->cur_us != ax->target_us;
}

static bool servo_any_moving(const struct envirobot_servo *s) {
    int i;

    for (i = 0; i < ENVIROBOT_SERVO_NUM_AXES; i++)
        if (servo_axis_moving(&s->axis[i]))
            return true;
    return false;
}

/* 약 20 ms마다 실행되어, 지난 실행 뒤 실제로 흐른 시간 × 속도만큼 각 축을 목표 쪽으로 옮긴다.
   타이머 올림과 작업 지연으로 간격이 늘어도 평균 속도가 DT 값과 같다.
   칩에 쓰는 곳은 여기와 첫 중립 이동뿐이어서 I2C 쓰기는 축당 초당 50번을 넘지 않는다 */
static void servo_work(struct work_struct *work) {
    struct envirobot_servo *s =
        container_of(to_delayed_work(work), struct envirobot_servo, work);
    bool moving = false;
    u64 now, elapsed;
    int i, ret;

    mutex_lock(&s->lock);
    now = ktime_get_ns();
    elapsed = min_t(u64, now - s->last_ns, SERVO_MAX_ELAPSED_NS);
    s->last_ns = now;

    for (i = 0; i < ENVIROBOT_SERVO_NUM_AXES; i++) {
        struct servo_axis *ax = &s->axis[i];
        u32 dist, next;
        u64 move;

        if (!servo_axis_moving(ax))
            continue;

        /* 속도(µs/s) × 시간(ns) ÷ 10^9 = 옮길 µs. 나머지는 버리지 않고 다음 실행으로 넘긴다 */
        move = div64_u64_rem((u64)ax->speed_us_per_s * elapsed + ax->rem,
                             NSEC_PER_SEC, &ax->rem);
        if (!move) {
            moving = true;
            continue;
        }

        /* u32 뺄셈이 음수로 넘어가지 않도록 큰 쪽에서 작은 쪽을 뺀다 */
        dist = ax->target_us > ax->cur_us ? ax->target_us - ax->cur_us
                                          : ax->cur_us - ax->target_us;
        if (move >= dist) {
            next = ax->target_us;
            ax->rem = 0;
        } else if (ax->target_us > ax->cur_us) {
            next = ax->cur_us + (u32)move;
        } else {
            next = ax->cur_us - (u32)move;
        }

        ret = servo_apply_us(s, ax, next);
        if (ret) {
            /* 같은 오류를 tick마다 되풀이하지 않도록 이 축의 이동을 멈춘다 */
            dev_err_ratelimited(s->dev, "%s apply failed: %d\n", servo_axis_names[i], ret);
            ax->target_us = ax->cur_us;
            continue;
        }
        ax->cur_us = next;
        if (next != ax->target_us)
            moving = true;
    }
    if (moving)
        schedule_delayed_work(&s->work, msecs_to_jiffies(SERVO_TICK_MS));
    mutex_unlock(&s->lock);
}

static int servo_set_target(struct envirobot_servo *s, const struct envirobot_servo_target *t) {
    struct servo_axis *ax;
    int ret = 0;

    if (t->axis >= ENVIROBOT_SERVO_NUM_AXES)
        return -EINVAL;
    ax = &s->axis[t->axis];
    /* 범위 밖을 끝값으로 잘라 내면 요청한 쪽이 실제 위치를 모르게 되므로 거부한다 */
    if (t->pulse_us < ax->min_us || t->pulse_us > ax->max_us)
        return -EINVAL;

    mutex_lock(&s->lock);
    /* 멈춰 있다가 출발하면 이 순간을 기준 시각으로 삼는다. 오래전 시각이 남아 있으면 첫 이동이 튄다 */
    if (!servo_any_moving(s))
        s->last_ns = ktime_get_ns();
    if (!servo_axis_moving(ax))
        ax->rem = 0;

    if (!ax->enabled) {
        /* 신호가 꺼져 있던 서보는 현재 위치를 몰라 속도 제한을 걸 수 없다.
           항상 중립부터 시작하게 해서 첫 이동이 어디로 갈지 예측할 수 있게 한다 */
        ret = servo_apply_us(s, ax, ax->neutral_us);
        if (ret)
            goto out;
        ax->enabled = true;
        ax->cur_us = ax->neutral_us;
    }
    ax->target_us = t->pulse_us;
    if (ax->target_us != ax->cur_us)
        schedule_delayed_work(&s->work, msecs_to_jiffies(SERVO_TICK_MS));
out:
    mutex_unlock(&s->lock);
    return ret;
}

/* 목표를 현재 위치로 바꾼다. 펄스는 계속 나가므로 서보가 자리를 지킨다 */
static void servo_stop(struct envirobot_servo *s) {
    int i;

    mutex_lock(&s->lock);
    for (i = 0; i < ENVIROBOT_SERVO_NUM_AXES; i++)
        s->axis[i].target_us = s->axis[i].cur_us;
    mutex_unlock(&s->lock);
}

static int servo_release(struct envirobot_servo *s) {
    int i, ret, err = 0;

    mutex_lock(&s->lock);
    for (i = 0; i < ENVIROBOT_SERVO_NUM_AXES; i++) {
        struct servo_axis *ax = &s->axis[i];

        if (!ax->enabled)
            continue;
        ret = servo_disable(ax);
        if (ret) {
            dev_err(s->dev, "%s disable failed: %d\n", servo_axis_names[i], ret);
            err = ret;
            continue;
        }
        ax->enabled = false;
        ax->target_us = ax->cur_us;
    }
    mutex_unlock(&s->lock);
    return err;
}

static void servo_get_state(struct envirobot_servo *s, struct envirobot_servo_state *st) {
    int i;

    memset(st, 0, sizeof(*st));
    mutex_lock(&s->lock);
    for (i = 0; i < ENVIROBOT_SERVO_NUM_AXES; i++) {
        const struct servo_axis *ax = &s->axis[i];

        st->axis[i].current_us = ax->cur_us;
        st->axis[i].target_us  = ax->target_us;
        st->axis[i].min_us     = ax->min_us;
        st->axis[i].max_us     = ax->max_us;
        st->axis[i].neutral_us = ax->neutral_us;
        st->axis[i].enabled    = ax->enabled;
    }
    mutex_unlock(&s->lock);
}

static long servo_ioctl(struct file *file, unsigned int cmd, unsigned long arg) {
    struct envirobot_servo *s =
        container_of(file->private_data, struct envirobot_servo, misc);
    void __user *uarg = (void __user *)arg;

    switch (cmd) {
    case ENVIROBOT_SERVO_SET_TARGET: {
        struct envirobot_servo_target t;

        if (copy_from_user(&t, uarg, sizeof(t)))
            return -EFAULT;
        return servo_set_target(s, &t);
    }
    case ENVIROBOT_SERVO_STOP:
        servo_stop(s);
        return 0;
    case ENVIROBOT_SERVO_RELEASE:
        return servo_release(s);
    case ENVIROBOT_SERVO_GET_STATE: {
        struct envirobot_servo_state st;

        servo_get_state(s, &st);
        if (copy_to_user(uarg, &st, sizeof(st)))
            return -EFAULT;
        return 0;
    }
    default:
        /* 모르는 ioctl 번호에는 ENOTTY를 돌려주는 것이 커널 관례다 */
        return -ENOTTY;
    }
}

static const struct file_operations servo_fops = {
    .owner          = THIS_MODULE,
    .unlocked_ioctl = servo_ioctl,
    /* 구조체가 __u32로만 되어 있어 32비트 프로그램도 같은 배치로 쓸 수 있다 */
    .compat_ioctl   = compat_ptr_ioctl,
    .llseek         = noop_llseek,
};

static int servo_parse_dt(struct envirobot_servo *s) {
    struct device *dev = s->dev;
    u32 min[ENVIROBOT_SERVO_NUM_AXES], max[ENVIROBOT_SERVO_NUM_AXES];
    u32 neutral[ENVIROBOT_SERVO_NUM_AXES], speed[ENVIROBOT_SERVO_NUM_AXES];
    int i, ret;

    /* 보정 없이 25 MHz로 돌면 펄스가 약 10 % 짧아지므로, 기본값을 두지 않고 반드시 적게 한다 */
    ret = device_property_read_u32(dev, "envirobot,osc-frequency-hz", &s->osc_hz);
    if (ret)
        return dev_err_probe(dev, ret, "envirobot,osc-frequency-hz missing\n");
    if (s->osc_hz < SERVO_OSC_MIN_HZ || s->osc_hz > SERVO_OSC_MAX_HZ)
        return dev_err_probe(dev, -EINVAL, "osc %u Hz out of range\n", s->osc_hz);

    ret = device_property_read_u32_array(dev, "envirobot,min-us", min, ENVIROBOT_SERVO_NUM_AXES);
    if (!ret)
        ret = device_property_read_u32_array(dev, "envirobot,max-us", max, ENVIROBOT_SERVO_NUM_AXES);
    if (!ret)
        ret = device_property_read_u32_array(dev, "envirobot,neutral-us", neutral,
                                             ENVIROBOT_SERVO_NUM_AXES);
    if (!ret)
        ret = device_property_read_u32_array(dev, "envirobot,max-speed-us-per-s", speed,
                                             ENVIROBOT_SERVO_NUM_AXES);
    if (ret)
        return dev_err_probe(dev, ret, "limit properties need %d values each\n",
                             ENVIROBOT_SERVO_NUM_AXES);

    for (i = 0; i < ENVIROBOT_SERVO_NUM_AXES; i++) {
        struct servo_axis *ax = &s->axis[i];

        if (min[i] < SERVO_ABS_MIN_US || max[i] > SERVO_ABS_MAX_US ||
            !(min[i] <= neutral[i] && neutral[i] <= max[i]))
            return dev_err_probe(dev, -EINVAL, "%s limits %u/%u/%u us invalid\n",
                                 servo_axis_names[i], min[i], neutral[i], max[i]);

        if (!speed[i])
            return dev_err_probe(dev, -EINVAL, "%s speed must be > 0\n", servo_axis_names[i]);
        ax->speed_us_per_s = speed[i];

        ax->min_us = min[i];
        ax->max_us = max[i];
        ax->neutral_us = neutral[i];
        ax->cur_us = ax->target_us = neutral[i];
    }

    s->period_ns = servo_to_nominal_ns(s, (u64)SERVO_PERIOD_US * NSEC_PER_USEC);
    return 0;
}

/* 출력은 Low(duty 0)로 둔 채 주기만 칩에 써서 PRE_SCALE을 정한다 */
static int servo_set_period(struct envirobot_servo *s, struct servo_axis *ax) {
    struct pwm_state st;

    pwm_init_state(ax->pwm, &st);
    st.period = s->period_ns;
    st.duty_cycle = 0;
    st.enabled = true;
    return pwm_apply_might_sleep(ax->pwm, &st);
}

/* 칩에 쓰지 않고 "지금 이 요청을 하면 어떤 주기가 나올지"를 드라이버에 물어 PRE_SCALE을 확인한다 */
static int servo_check_period(struct envirobot_servo *s, struct servo_axis *ax) {
    struct pwm_waveform wf = {
        .period_length_ns = s->period_ns,
        .duty_length_ns   = servo_to_nominal_ns(s, (u64)ax->neutral_us * NSEC_PER_USEC),
    };
    int ret;

    ret = pwm_round_waveform_might_sleep(ax->pwm, &wf);
    if (ret < 0)
        return dev_err_probe(s->dev, ret, "period round failed\n");
    /* 1은 요청보다 긴 주기만 낼 수 있다는 뜻이다. 짧은 쪽으로 PRE_SCALE 한 칸 이상 차이 나도
       다른 사용자가 남긴 PRE_SCALE을 바꾸지 못한 것이다 */
    if (ret > 0 || s->period_ns - wf.period_length_ns >= SERVO_PRESCALE_STEP_NS)
        return dev_err_probe(s->dev, -EBUSY,
                             "period %llu ns requested, chip gives %llu ns (other PCA9685 channel in use?)\n",
                             s->period_ns, wf.period_length_ns);
    return 0;
}

static void servo_shutdown_action(void *data) {
    struct envirobot_servo *s = data;

    /* work가 다시 칩에 쓰지 않게 먼저 멈춘 뒤 신호를 끈다 */
    cancel_delayed_work_sync(&s->work);
    servo_release(s);
}

static int servo_probe(struct platform_device *pdev) {
    struct device *dev = &pdev->dev;
    struct envirobot_servo *s;
    struct servo_axis *pitch, *yaw;
    int ret;

    s = devm_kzalloc(dev, sizeof(*s), GFP_KERNEL);
    if (!s)
        return -ENOMEM;
    s->dev = dev;
    ret = devm_mutex_init(dev, &s->lock);
    if (ret)
        return ret;
    INIT_DELAYED_WORK(&s->work, servo_work);

    ret = servo_parse_dt(s);
    if (ret)
        return ret;

    pitch = &s->axis[ENVIROBOT_SERVO_AXIS_PITCH];
    yaw = &s->axis[ENVIROBOT_SERVO_AXIS_YAW];

    /* pwm-pca9685는 요청된 채널이 둘 이상이면 PRE_SCALE을 바꾸지 못한다.
       그래서 pitch만 받은 상태에서 주기를 먼저 정하고, 그 뒤에 yaw를 받는다 */
    pitch->pwm = devm_pwm_get(dev, servo_axis_names[ENVIROBOT_SERVO_AXIS_PITCH]);
    if (IS_ERR(pitch->pwm))
        return dev_err_probe(dev, PTR_ERR(pitch->pwm), "pitch pwm get failed\n");
    ret = servo_set_period(s, pitch);
    if (ret)
        return dev_err_probe(dev, ret, "set period failed\n");

    yaw->pwm = devm_pwm_get(dev, servo_axis_names[ENVIROBOT_SERVO_AXIS_YAW]);
    if (IS_ERR(yaw->pwm))
        return dev_err_probe(dev, PTR_ERR(yaw->pwm), "yaw pwm get failed\n");

    ret = servo_check_period(s, yaw);
    if (ret)
        return ret;

    /* 서보의 현재 위치를 모르므로 probe에서는 펄스를 내지 않는다. 첫 SET_TARGET이 중립부터 시작한다 */
    ret = servo_disable(pitch);
    if (!ret)
        ret = servo_disable(yaw);
    if (ret)
        return dev_err_probe(dev, ret, "disable failed\n");

    /* devm은 역순으로 푼다. pwm보다 뒤에 등록해야 pwm을 돌려주기 전에 신호를 끈다 */
    ret = devm_add_action_or_reset(dev, servo_shutdown_action, s);
    if (ret)
        return ret;

    /* 노드를 만들면 바로 open될 수 있으므로 준비가 모두 끝난 뒤 마지막에 등록한다 */
    s->misc.minor  = MISC_DYNAMIC_MINOR;
    s->misc.name   = ENVIROBOT_SERVO_DEV_NAME;
    s->misc.fops   = &servo_fops;
    s->misc.parent = dev;
    ret = misc_register(&s->misc);
    if (ret)
        return dev_err_probe(dev, ret, "misc register failed\n");

    platform_set_drvdata(pdev, s);
    dev_info(dev, "probed osc=%u Hz period=%llu ns pitch=%u-%u yaw=%u-%u us speed=%u/%u us/s\n",
             s->osc_hz, s->period_ns, pitch->min_us, pitch->max_us,
             yaw->min_us, yaw->max_us, pitch->speed_us_per_s, yaw->speed_us_per_s);
    return 0;
}

static void servo_remove(struct platform_device *pdev) {
    struct envirobot_servo *s = platform_get_drvdata(pdev);

    /* 노드부터 없앤다. 이후 devm이 work 취소·신호 끔 → pwm 반납 → 메모리 해제 순으로 푼다 */
    misc_deregister(&s->misc);
    dev_info(&pdev->dev, "removed\n");
}

static const struct of_device_id servo_of_match[] = {
    { .compatible = "envirobot,servo" },
    { }
};
MODULE_DEVICE_TABLE(of, servo_of_match);

static struct platform_driver servo_driver = {
    .driver = {
        .name           = "envirobot-servo",
        .of_match_table = servo_of_match,
    },
    .probe  = servo_probe,
    .remove = servo_remove,
};
module_platform_driver(servo_driver);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("EnviroBot");
MODULE_DESCRIPTION("EnviroBot servo driver: PCA9685 PWM consumer with limits, rate and clock correction");
