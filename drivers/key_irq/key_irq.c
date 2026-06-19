/*
 * key_irq.c — 中断机制练习：上半部 + 下半部(workqueue)
 *
 * DTS 节点:
 *   key_test {
 *       compatible = "hxl,key-irq";
 *       key-gpios = <&gpio1 2 GPIO_ACTIVE_LOW>;
 *       led-gpios = <&gpio1 4 GPIO_ACTIVE_HIGH>;
 *   };
 *
 * 按键按下 → 中断上半部(打印→关中断→调度work) → 下半部(消抖→翻转LED→开中断)
 */

#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/of.h>
#include <linux/of_gpio.h>
#include <linux/gpio.h>
#include <linux/interrupt.h>
#include <linux/workqueue.h>
#include <linux/platform_device.h>
#include <linux/delay.h>

static int key_gpio;
static int led_gpio;
static int led_state;
static int key_irq;
static struct work_struct key_work;

/* ========== 下半部：workqueue ========== */
static void key_work_handler(struct work_struct *work)
{
    msleep(50);                          /* 消抖 */
    led_state = !led_state;
    gpio_set_value(led_gpio, led_state); /* 翻转 LED */
    pr_info("key_irq: LED toggled (bottom half done)\n");
    enable_irq(key_irq);                 /* 重新打开中断 */
}

/* ========== 上半部：中断 handler ========== */
static irqreturn_t key_isr(int irq, void *dev_id)
{
    pr_info("key_irq: pressed! (top half)\n");
    disable_irq_nosync(irq);             /* 关中断，防抖动 */
    schedule_work(&key_work);            /* 交给下半部 */
    return IRQ_HANDLED;
}

/* ========== probe ========== */
static int key_irq_probe(struct platform_device *pdev)
{
    struct device_node *np = pdev->dev.of_node;
    int ret;

    /* 读 key GPIO */
    key_gpio = of_get_named_gpio(np, "key-gpios", 0);
    if (!gpio_is_valid(key_gpio)) { pr_err("key_irq: invalid key gpio\n"); return -EINVAL; }
    ret = gpio_request(key_gpio, "key_irq_key");
    if (ret) { pr_err("key_irq: request key gpio failed\n"); return ret; }
    gpio_direction_input(key_gpio);

    /* 读 LED GPIO */
    led_gpio = of_get_named_gpio(np, "led-gpios", 0);
    if (!gpio_is_valid(led_gpio)) { pr_err("key_irq: invalid led gpio\n"); ret = -EINVAL; goto err_key; }
    ret = gpio_request(led_gpio, "key_irq_led");
    if (ret) { pr_err("key_irq: request led gpio failed\n"); goto err_key; }
    gpio_direction_output(led_gpio, 0);

    /* GPIO → IRQ 号 */
    key_irq = gpio_to_irq(key_gpio);
    if (key_irq < 0) { ret = key_irq; goto err_led; }

    /* 注册中断（上半部 = key_isr），下降沿触发 */
    ret = request_irq(key_irq, key_isr,
                      IRQF_TRIGGER_FALLING,
                      "key_irq", NULL);
    if (ret) { pr_err("key_irq: request_irq failed, ret=%d\n", ret); goto err_led; }

    /* 初始化 workqueue 下半部 */
    INIT_WORK(&key_work, key_work_handler);

    pr_info("key_irq: probed, key=GPIO%d irq=%d, led=GPIO%d\n", key_gpio, key_irq, led_gpio);
    return 0;

err_led:
    gpio_free(led_gpio);
err_key:
    gpio_free(key_gpio);
    return ret;
}

/* ========== remove ========== */
static int key_irq_remove(struct platform_device *pdev)
{
    free_irq(key_irq, NULL);
    cancel_work_sync(&key_work);          /* 等下半部跑完 */
    gpio_free(led_gpio);
    gpio_free(key_gpio);
    pr_info("key_irq: removed\n");
    return 0;
}

static const struct of_device_id key_irq_match[] = {
    { .compatible = "hxl,key-irq" },
    {},
};
MODULE_DEVICE_TABLE(of, key_irq_match);

static struct platform_driver key_irq_driver = {
    .driver = { .name = "key_irq", .of_match_table = key_irq_match },
    .probe  = key_irq_probe,
    .remove = key_irq_remove,
};
module_platform_driver(key_irq_driver);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("hxl");
