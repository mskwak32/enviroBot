// SPDX-License-Identifier: GPL-2.0
/**
 * EnviroBot Phase 3.1 HDC1080 온도·습도 센서 I2C 드라이버
 * DT의 "ti,hdc1080" 장치와 매칭되면 ID를 확인하고 misc 장치를 등록한다
 * read() 한 번마다 측정을 시작하고 기다린 뒤 온도·습도·측정 시각을 돌려준다
 */

#include <linux/delay.h>
#include <linux/fs.h>
#include <linux/i2c.h>
#include <linux/miscdevice.h>
#include <linux/mod_devicetable.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/timekeeping.h>
#include <linux/uaccess.h>

#include "envirobot_hdc1080.h"

#define HDC1080_REG_TEMP       0x00
#define HDC1080_REG_CONFIG     0x02
#define HDC1080_REG_MANUF_ID   0xFE
#define HDC1080_REG_DEVICE_ID  0xFF

#define HDC1080_MANUF_ID       0x5449   /* ASCII "TI" */
#define HDC1080_DEVICE_ID      0x1050
/* MODE=1(온도→습도 연속 측정), 온도·습도 14비트, 히터 끔. 리셋 값과 같다 */
#define HDC1080_CONFIG_DEFAULT 0x1000
/* 14비트 변환 시간 온도 6.35 ms + 습도 6.5 ms에 여유를 둔다 */
#define HDC1080_CONV_MS        20

struct hdc1080 {
    struct i2c_client *client;
    struct miscdevice misc;
    struct mutex lock;   /* 측정 한 번(트리거~읽기)이 다른 측정과 섞이지 않게 한다 */
};

static int hdc1080_measure(struct hdc1080 *hdc, struct hdc1080_sample *s) {
    struct i2c_client *client = hdc->client;
    u8 buf[4];
    u16 raw_t, raw_h;
    int ret;

    if (mutex_lock_interruptible(&hdc->lock))
        return -ERESTARTSYS;

    /* 포인터를 0x00(온도)으로 쓰는 것 자체가 측정 시작 명령이다 */
    ret = i2c_smbus_write_byte(client, HDC1080_REG_TEMP);
    if (ret)
        goto out;

    /* 변환 중에 읽으면 센서가 NACK한다 */
    msleep(HDC1080_CONV_MS);

    /* 포인터를 다시 쓰지 않고 바로 읽는다. 다시 쓰면 측정이 새로 시작된다 */
    ret = i2c_master_recv(client, buf, sizeof(buf));
    if (ret < 0)
        goto out;
    if (ret != sizeof(buf)) {
        ret = -EIO;
        goto out;
    }
    s->timestamp_ns = ktime_get_boottime_ns();

    /* 센서는 큰 자리 바이트를 먼저 보낸다(빅 엔디언) */
    raw_t = (buf[0] << 8) | buf[1];
    raw_h = (buf[2] << 8) | buf[3];

    /* 커널은 실수를 쓰지 않으므로 밀리 단위 정수로 계산한다. ÷2^16은 16비트 시프트.
       raw × 165000은 32비트를 넘으므로 64비트로 곱한다 */
    s->temp_mc = (s32)(((u64)raw_t * 165000) >> 16) - 40000;
    s->humidity_mpct = (u32)(((u64)raw_h * 100000) >> 16);
    ret = 0;
out:
    mutex_unlock(&hdc->lock);
    return ret;
}

/*
 * 읽을 때마다 새 측정을 돌려주므로 파일 끝(0 반환)이 없다.
 * 그래서 cat으로 읽으면 멈추지 않는다. 시험 프로그램으로 읽는다
 */
static ssize_t hdc1080_read(struct file *file, char __user *ubuf,
                            size_t count, loff_t *ppos) {
    /* misc 코어가 open 때 private_data에 miscdevice 주소를 넣어 둔다 */
    struct hdc1080 *hdc = container_of(file->private_data, struct hdc1080, misc);
    struct hdc1080_sample sample = {};
    int ret;

    /* 구조체 단위로만 준다. 일부만 주면 값이 잘린 채 전달된다 */
    if (count < sizeof(sample))
        return -EINVAL;

    ret = hdc1080_measure(hdc, &sample);
    if (ret)
        return ret;

    if (copy_to_user(ubuf, &sample, sizeof(sample)))
        return -EFAULT;
    return sizeof(sample);
}

static const struct file_operations hdc1080_fops = {
    .owner = THIS_MODULE,   /* 파일이 열려 있는 동안 모듈이 내려가지 않게 한다 */
    .read  = hdc1080_read,
};

static int hdc1080_probe(struct i2c_client *client) {
    struct device *dev = &client->dev;
    struct hdc1080 *hdc;
    int manuf, devid, ret;

    /* 쓰는 전송 방식(원시 I2C, SMBus 바이트 쓰기·word 읽기·쓰기)을 어댑터가 지원하는지 먼저 본다 */
    if (!i2c_check_functionality(client->adapter,
                                 I2C_FUNC_I2C | I2C_FUNC_SMBUS_BYTE |
                                 I2C_FUNC_SMBUS_WORD_DATA))
        return -EOPNOTSUPP;

    /* SMBus word는 리틀 엔디언으로 묶으므로 swapped 함수로 센서 순서에 맞춘다 */
    manuf = i2c_smbus_read_word_swapped(client, HDC1080_REG_MANUF_ID);
    if (manuf < 0)
        return dev_err_probe(dev, manuf, "manufacturer id read failed\n");
    devid = i2c_smbus_read_word_swapped(client, HDC1080_REG_DEVICE_ID);
    if (devid < 0)
        return dev_err_probe(dev, devid, "device id read failed\n");
    if (manuf != HDC1080_MANUF_ID || devid != HDC1080_DEVICE_ID)
        return dev_err_probe(dev, -ENODEV,
                             "unexpected id manuf=0x%04x dev=0x%04x\n",
                             manuf, devid);

    /* 전원이 유지된 채 다른 드라이버가 설정을 바꿨을 수 있으므로 기본값으로 맞춘다 */
    ret = i2c_smbus_write_word_swapped(client, HDC1080_REG_CONFIG,
                                       HDC1080_CONFIG_DEFAULT);
    if (ret)
        return dev_err_probe(dev, ret, "config write failed\n");

    /* devm_: 장치와 드라이버의 연결이 풀릴 때 자동으로 해제된다 */
    hdc = devm_kzalloc(dev, sizeof(*hdc), GFP_KERNEL);
    if (!hdc)
        return -ENOMEM;

    hdc->client = client;
    mutex_init(&hdc->lock);
    hdc->misc.minor  = MISC_DYNAMIC_MINOR;
    hdc->misc.name   = HDC1080_DEV_NAME;   /* 이름이 고정이라 센서 하나만 지원한다 */
    hdc->misc.fops   = &hdc1080_fops;
    hdc->misc.parent = dev;                /* sysfs에서 /dev 장치가 1-0040 아래에 놓인다 */
    i2c_set_clientdata(client, hdc);       /* remove에서 다시 꺼내 쓴다 */

    /* 등록 즉시 사용자가 열 수 있으므로 준비가 모두 끝난 뒤 마지막에 등록한다 */
    ret = misc_register(&hdc->misc);
    if (ret)
        return dev_err_probe(dev, ret, "misc register failed\n");

    dev_info(dev, "probed, /dev/%s\n", HDC1080_DEV_NAME);
    return 0;
}

/*
 * 파일이 열린 채 sysfs unbind로 연결을 풀면 hdc가 먼저 해제될 수 있다.
 * 학습용이라 이 경우는 다루지 않는다. rmmod는 .owner 덕분에 열린 동안 거부된다
 */
static void hdc1080_remove(struct i2c_client *client) {
    struct hdc1080 *hdc = i2c_get_clientdata(client);

    misc_deregister(&hdc->misc);
    dev_info(&client->dev, "removed\n");
}

/* DT의 compatible과 비교하는 표. 마지막 빈 항목이 표의 끝 표시다 */
static const struct of_device_id hdc1080_of_match[] = {
    { .compatible = "ti,hdc1080" },
    { }
};
MODULE_DEVICE_TABLE(of, hdc1080_of_match);

/* DT 없이 이름("hdc1080")으로 만든 장치와 비교하는 표 */
static const struct i2c_device_id hdc1080_id[] = {
    { "hdc1080" },
    { }
};
MODULE_DEVICE_TABLE(i2c, hdc1080_id);

static struct i2c_driver hdc1080_driver = {
    .driver = {
        .name           = "envirobot-hdc1080",
        .of_match_table = hdc1080_of_match,
    },
    .probe    = hdc1080_probe,
    .remove   = hdc1080_remove,
    .id_table = hdc1080_id,
};
/* init에서 i2c_add_driver(), exit에서 i2c_del_driver()를 호출하는 코드를 만든다 */
module_i2c_driver(hdc1080_driver);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("EnviroBot");
MODULE_DESCRIPTION("EnviroBot HDC1080 temperature/humidity I2C driver");
