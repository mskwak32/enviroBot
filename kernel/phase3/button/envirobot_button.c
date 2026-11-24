// SPDX-License-Identifier: GPL-2.0
/**
 * EnviroBot Phase 3.1 platform driver 실습 (3.2 버튼 드라이버의 뼈대)
 * DT 루트의 "envirobot,button" 노드와 매칭되면 속성과 GPIO 자원을 얻고 현재 레벨을 읽는다
 * IRQ, debounce 처리, 사용자 공간 전달은 3.2에서 더한다
 */

#include <linux/err.h>
#include <linux/gpio/consumer.h>
#include <linux/mod_devicetable.h>
#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/property.h>

#define ENVIROBOT_BUTTON_DEBOUNCE_MS 20   /* DT에 debounce-interval이 없을 때 */

struct envirobot_button {
    struct gpio_desc *gpio;
    u32 debounce_ms;
};

static int envirobot_button_probe(struct platform_device *pdev) {
    struct device *dev = &pdev->dev;
    struct envirobot_button *btn;
    const char *label = "unnamed";
    int level;

    btn = devm_kzalloc(dev, sizeof(*btn), GFP_KERNEL);
    if (!btn)
        return -ENOMEM;

    /* 선택 속성이라 없으면 기본값을 둔다. 읽기 실패는 오류로 보지 않는다 */
    device_property_read_string(dev, "label", &label);
    if (device_property_read_u32(dev, "debounce-interval", &btn->debounce_ms))
        btn->debounce_ms = ENVIROBOT_BUTTON_DEBOUNCE_MS;

    /* "button-gpios" 속성의 GPIO를 입력으로 얻는다. 다른 드라이버가 쓰는 핀이면 실패한다.
       해제는 장치와 드라이버의 연결이 풀릴 때 devm이 한다 */
    btn->gpio = devm_gpiod_get(dev, "button", GPIOD_IN);
    if (IS_ERR(btn->gpio))
        return dev_err_probe(dev, PTR_ERR(btn->gpio), "button gpio get failed\n");

    /* RP1 GPIO는 PCIe 너머에 있어 접근 중 잠들 수 있으므로 _cansleep 판을 쓴다 */
    level = gpiod_get_value_cansleep(btn->gpio);
    if (level < 0)
        return dev_err_probe(dev, level, "button gpio read failed\n");

    platform_set_drvdata(pdev, btn);
    dev_info(dev, "probed label=%s debounce=%ums level=%d\n",
             label, btn->debounce_ms, level);
    return 0;
}

static void envirobot_button_remove(struct platform_device *pdev) {
    /* 얻은 자원은 모두 devm이라 여기서 해제할 것이 없다. 호출 시점만 남긴다 */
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
MODULE_DESCRIPTION("EnviroBot button platform driver (Phase 3.1 skeleton)");
