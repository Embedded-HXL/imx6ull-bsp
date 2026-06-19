/*
 * custom_led.c  —  platform_driver 完整示例
 *
 * DTS 节点 (hxl_led): compatible="hxl,custom-led"; gpios=<&gpio1 1 GPIO_ACTIVE_HIGH>;
 *
 * 接口:
 *   /dev/custom_led                       echo 1 > ... 开/闪烁  echo 0 > ... 关
 *   /sys/kernel/custom_led/interval       cat 查看    echo 200 > ... 改频率
 */

#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/init.h>
#include <linux/fs.h>
#include <linux/gpio.h>
#include <linux/uaccess.h>
#include <linux/cdev.h>
#include <linux/device.h>
#include <linux/timer.h>
#include <linux/jiffies.h>
#include <linux/kobject.h>
#include <linux/sysfs.h>
#include <linux/of_gpio.h>
#include <linux/of.h>
#include <linux/platform_device.h>

#define DEV_NAME "custom_led"

static dev_t             devno;
static struct cdev       cdev;
static struct class     *cls;
static struct kobject   *kobj;
static struct timer_list timer;
static int               toggle;
static int               interval = 500;
static int               led_gpio;

/* ========== 定时器回调 ========== */
static void timer_cb(unsigned long data)
{
    toggle = !toggle;
    gpio_set_value(led_gpio, toggle);
    mod_timer(&timer, jiffies + msecs_to_jiffies(interval));
}

/* ========== 字符驱动: /dev/custom_led ========== */
static ssize_t led_write(struct file *f, const char __user *buf,
                         size_t count, loff_t *off)
{
    char k = 0;
    if (count && copy_from_user(&k, buf, 1)) return -EFAULT;
    if (k == '1') {
        toggle = 1;
        gpio_set_value(led_gpio, 1);
        mod_timer(&timer, jiffies + msecs_to_jiffies(interval));
    } else if (k == '0') {
        del_timer(&timer);
        gpio_set_value(led_gpio, 0);
    } else return -EINVAL;
    return count;
}
static int led_open(struct inode *i, struct file *f)  { return 0; }
static int led_release(struct inode *i, struct file *f) { return 0; }

static const struct file_operations fops = {
    .owner   = THIS_MODULE,
    .open    = led_open,
    .release = led_release,
    .write   = led_write,
};

/* ========== sysfs: interval ========== */
static ssize_t interval_show(struct kobject *k, struct kobj_attribute *a, char *buf)
{
    return sprintf(buf, "%d\n", interval);
}
static ssize_t interval_store(struct kobject *k, struct kobj_attribute *a,
                              const char *buf, size_t count)
{
    int v;
    sscanf(buf, "%d", &v);
    if (v < 10) v = 10; if (v > 5000) v = 5000;
    interval = v;
    return count;
}
static struct kobj_attribute interval_attr =
    __ATTR(interval, 0664, interval_show, interval_store);
static struct attribute *attrs[] = { &interval_attr.attr, NULL };
static struct attribute_group attr_group = { .attrs = attrs };

/* ========== 核心: platform_driver probe ========== */
static int custom_led_probe(struct platform_device *pdev)
{
    struct device_node *np = pdev->dev.of_node;
    int ret;

    /* ① 从设备树读 GPIO —— 不再 #define 写死 */
    led_gpio = of_get_named_gpio(np, "gpios", 0);
    if (!gpio_is_valid(led_gpio)) { pr_err("custom_led: invalid gpio\n"); return -EINVAL; }

    /* ② 从设备树读间隔 —— 没有就用默认 500 */
    of_property_read_u32(np, "blink-interval", &interval);

    ret = gpio_request(led_gpio, "custom_led");
    if (ret) return ret;
    gpio_direction_output(led_gpio, 0);

    /* ③ 字符设备 */
    ret = alloc_chrdev_region(&devno, 0, 1, DEV_NAME);
    if (ret) goto err_gpio;
    cdev_init(&cdev, &fops); cdev.owner = THIS_MODULE;
    ret = cdev_add(&cdev, devno, 1);
    if (ret) goto err_chrdev;
    cls = class_create(THIS_MODULE, DEV_NAME);
    if (IS_ERR(cls)) { ret = PTR_ERR(cls); goto err_cdev; }
    device_create(cls, NULL, devno, NULL, DEV_NAME);

    /* ④ sysfs */
    kobj = kobject_create_and_add("custom_led", kernel_kobj);
    if (!kobj) { ret = -ENOMEM; goto err_device; }
    ret = sysfs_create_group(kobj, &attr_group);
    if (ret) { kobject_put(kobj); goto err_device; }

    /* ⑤ 定时器 */
    setup_timer(&timer, timer_cb, 0);

    pr_info("custom_led: probed, gpio=%d, interval=%dms\n", led_gpio, interval);
    return 0;

err_device:   device_destroy(cls, devno); class_destroy(cls);
err_cdev:     cdev_del(&cdev);
err_chrdev:   unregister_chrdev_region(devno, 1);
err_gpio:     gpio_free(led_gpio);
    return ret;
}

/* ========== remove ========== */
static int custom_led_remove(struct platform_device *pdev)
{
    del_timer_sync(&timer);
    sysfs_remove_group(kobj, &attr_group); kobject_put(kobj);
    device_destroy(cls, devno); class_destroy(cls);
    cdev_del(&cdev); unregister_chrdev_region(devno, 1);
    gpio_set_value(led_gpio, 0); gpio_free(led_gpio);
    pr_info("custom_led: removed\n");
    return 0;
}

/* ========== 匹配表: DTS compatible → 本驱动 ========== */
static const struct of_device_id custom_led_of_match[] = {
    { .compatible = "hxl,custom-led" },
    {},
};
MODULE_DEVICE_TABLE(of, custom_led_of_match);

static struct platform_driver custom_led_driver = {
    .driver = {
        .name           = "custom_led",
        .of_match_table = custom_led_of_match,
    },
    .probe  = custom_led_probe,
    .remove = custom_led_remove,
};
module_platform_driver(custom_led_driver);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("hxl");
