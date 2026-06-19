/*
 * ssd1306.c — SSD1306 OLED I2C 驱动 (带显示功能)
 *
 * 功能:
 *   1. probe 时初始化 OLED，显示 "Hello Linux!"
 *   2. echo "xxx" > /sys/kernel/ssd1306/text  可在屏幕上写字
 *   3. cat /sys/kernel/ssd1306/status          读状态字节
 *   4. echo 0xXX > /sys/kernel/ssd1306/cmd     发单条命令
 */

#include <linux/module.h>
#include <linux/i2c.h>
#include <linux/of.h>
#include <linux/sysfs.h>
#include <linux/kobject.h>
#include <linux/delay.h>
#include <linux/slab.h>

static struct i2c_client *ssd1306_client;

/* ========== OLED 参数 ========== */
#define OLED_WIDTH   128
#define OLED_HEIGHT   64
#define OLED_PAGES     8   /* 64/8 = 8 pages */
#define FB_SIZE      (OLED_WIDTH * OLED_PAGES)  /* 1024 bytes */

static u8 *fb;  /* 帧缓冲: 1024 字节，每个 bit 对应一个像素 */

/* ========== 5x7 字体 (ASCII 32-127) ========== */
/* 简版: 每个字符 5 列 × 1 字节(8 行)，空格 = 全零 */
static const u8 font5x7[][5] = {
    [0]   = {0x00,0x00,0x00,0x00,0x00}, /* space */
    ['!'-32]  = {0x00,0x00,0x5F,0x00,0x00},
    ['"'-32]  = {0x00,0x07,0x00,0x07,0x00},
    ['#'-32]  = {0x14,0x7F,0x14,0x7F,0x14},
    ['$'-32]  = {0x24,0x2A,0x7F,0x2A,0x12},
    ['%'-32]  = {0x23,0x13,0x08,0x64,0x62},
    ['&'-32]  = {0x36,0x49,0x55,0x22,0x50},
    ['\''-32] = {0x00,0x05,0x03,0x00,0x00},
    ['('-32]  = {0x00,0x1C,0x22,0x41,0x00},
    [')'-32]  = {0x00,0x41,0x22,0x1C,0x00},
    ['*'-32]  = {0x08,0x2A,0x1C,0x2A,0x08},
    ['+'-32]  = {0x08,0x08,0x3E,0x08,0x08},
    [','-32]  = {0x00,0x50,0x30,0x00,0x00},
    ['-'-32]  = {0x08,0x08,0x08,0x08,0x08},
    ['.'-32]  = {0x00,0x60,0x60,0x00,0x00},
    ['/'-32]  = {0x20,0x10,0x08,0x04,0x02},
    ['0'-32]  = {0x3E,0x51,0x49,0x45,0x3E},
    ['1'-32]  = {0x00,0x42,0x7F,0x40,0x00},
    ['2'-32]  = {0x42,0x61,0x51,0x49,0x46},
    ['3'-32]  = {0x21,0x41,0x45,0x4B,0x31},
    ['4'-32]  = {0x18,0x14,0x12,0x7F,0x10},
    ['5'-32]  = {0x27,0x45,0x45,0x45,0x39},
    ['6'-32]  = {0x3C,0x4A,0x49,0x49,0x30},
    ['7'-32]  = {0x01,0x71,0x09,0x05,0x03},
    ['8'-32]  = {0x36,0x49,0x49,0x49,0x36},
    ['9'-32]  = {0x06,0x49,0x49,0x29,0x1E},
    [':'-32]  = {0x00,0x36,0x36,0x00,0x00},
    [';'-32]  = {0x00,0x56,0x36,0x00,0x00},
    ['<'-32]  = {0x00,0x08,0x14,0x22,0x41},
    ['='-32]  = {0x14,0x14,0x14,0x14,0x14},
    ['>'-32]  = {0x41,0x22,0x14,0x08,0x00},
    ['?'-32]  = {0x02,0x01,0x51,0x09,0x06},
    ['@'-32]  = {0x32,0x49,0x79,0x41,0x3E},
    ['A'-32]  = {0x7E,0x11,0x11,0x11,0x7E},
    ['B'-32]  = {0x7F,0x49,0x49,0x49,0x36},
    ['C'-32]  = {0x3E,0x41,0x41,0x41,0x22},
    ['D'-32]  = {0x7F,0x41,0x41,0x22,0x1C},
    ['E'-32]  = {0x7F,0x49,0x49,0x49,0x41},
    ['F'-32]  = {0x7F,0x09,0x09,0x01,0x01},
    ['G'-32]  = {0x3E,0x41,0x41,0x51,0x32},
    ['H'-32]  = {0x7F,0x08,0x08,0x08,0x7F},
    ['I'-32]  = {0x00,0x41,0x7F,0x41,0x00},
    ['J'-32]  = {0x20,0x40,0x41,0x3F,0x01},
    ['K'-32]  = {0x7F,0x08,0x14,0x22,0x41},
    ['L'-32]  = {0x7F,0x40,0x40,0x40,0x40},
    ['M'-32]  = {0x7F,0x02,0x04,0x02,0x7F},
    ['N'-32]  = {0x7F,0x04,0x08,0x10,0x7F},
    ['O'-32]  = {0x3E,0x41,0x41,0x41,0x3E},
    ['P'-32]  = {0x7F,0x09,0x09,0x09,0x06},
    ['Q'-32]  = {0x3E,0x41,0x51,0x21,0x5E},
    ['R'-32]  = {0x7F,0x09,0x19,0x29,0x46},
    ['S'-32]  = {0x46,0x49,0x49,0x49,0x31},
    ['T'-32]  = {0x01,0x01,0x7F,0x01,0x01},
    ['U'-32]  = {0x3F,0x40,0x40,0x40,0x3F},
    ['V'-32]  = {0x1F,0x20,0x40,0x20,0x1F},
    ['W'-32]  = {0x7F,0x20,0x18,0x20,0x7F},
    ['X'-32]  = {0x63,0x14,0x08,0x14,0x63},
    ['Y'-32]  = {0x03,0x04,0x78,0x04,0x03},
    ['Z'-32]  = {0x61,0x51,0x49,0x45,0x43},
    ['['-32]  = {0x00,0x00,0x7F,0x41,0x41},
    ['\\'-32] = {0x02,0x04,0x08,0x10,0x20},
    [']'-32]  = {0x41,0x41,0x7F,0x00,0x00},
    ['^'-32]  = {0x04,0x02,0x01,0x02,0x04},
    ['_'-32]  = {0x40,0x40,0x40,0x40,0x40},
    ['`'-32]  = {0x00,0x01,0x02,0x04,0x00},
    ['a'-32]  = {0x20,0x54,0x54,0x54,0x78},
    ['b'-32]  = {0x7F,0x48,0x44,0x44,0x38},
    ['c'-32]  = {0x38,0x44,0x44,0x44,0x20},
    ['d'-32]  = {0x38,0x44,0x44,0x48,0x7F},
    ['e'-32]  = {0x38,0x54,0x54,0x54,0x18},
    ['f'-32]  = {0x08,0x7E,0x09,0x01,0x02},
    ['g'-32]  = {0x08,0x14,0x54,0x54,0x3C},
    ['h'-32]  = {0x7F,0x08,0x04,0x04,0x78},
    ['i'-32]  = {0x00,0x44,0x7D,0x40,0x00},
    ['j'-32]  = {0x20,0x40,0x44,0x3D,0x00},
    ['k'-32]  = {0x00,0x7F,0x10,0x28,0x44},
    ['l'-32]  = {0x00,0x41,0x7F,0x40,0x00},
    ['m'-32]  = {0x7C,0x04,0x18,0x04,0x78},
    ['n'-32]  = {0x7C,0x08,0x04,0x04,0x78},
    ['o'-32]  = {0x38,0x44,0x44,0x44,0x38},
    ['p'-32]  = {0x7C,0x14,0x14,0x14,0x08},
    ['q'-32]  = {0x08,0x14,0x14,0x18,0x7C},
    ['r'-32]  = {0x7C,0x08,0x04,0x04,0x08},
    ['s'-32]  = {0x48,0x54,0x54,0x54,0x20},
    ['t'-32]  = {0x04,0x3F,0x44,0x40,0x20},
    ['u'-32]  = {0x3C,0x40,0x40,0x20,0x7C},
    ['v'-32]  = {0x1C,0x20,0x40,0x20,0x1C},
    ['w'-32]  = {0x3C,0x40,0x30,0x40,0x3C},
    ['x'-32]  = {0x44,0x28,0x10,0x28,0x44},
    ['y'-32]  = {0x0C,0x50,0x50,0x50,0x3C},
    ['z'-32]  = {0x44,0x64,0x54,0x4C,0x44},
};

/* ========== I2C 底层读写 ========== */

static int ssd1306_write_cmd(u8 cmd)
{
    u8 buf[2] = { 0x00, cmd };
    int ret = i2c_master_send(ssd1306_client, buf, 2);
    return (ret == 2) ? 0 : -EIO;
}

static int ssd1306_write_cmds(const u8 *cmds, int len)
{
    int i, ret;
    for (i = 0; i < len; i++) {
        ret = ssd1306_write_cmd(cmds[i]);
        if (ret) return ret;
    }
    return 0;
}

/* 写一页(8行)的数据到 OLED 的 GDDRAM */
static int ssd1306_write_page(int page, const u8 *data, int len)
{
    u8 *buf;
    int ret;
    int actual = min(len, OLED_WIDTH);

    /* 设置页地址和列起始地址 */
    ssd1306_write_cmd(0xB0 + page);  /* 页地址 */
    ssd1306_write_cmd(0x00);          /* 列低 4 位 */
    ssd1306_write_cmd(0x10);          /* 列高 4 位 */

    /* 控制字节 0x40 + data */
    buf = kmalloc(actual + 1, GFP_KERNEL);
    if (!buf) return -ENOMEM;
    buf[0] = 0x40;
    memcpy(buf + 1, data, actual);
    ret = i2c_master_send(ssd1306_client, buf, actual + 1);
    kfree(buf);
    return (ret == actual + 1) ? 0 : -EIO;
}

static int ssd1306_read_status(void)
{
    u8 ctrl = 0x00, status;
    int ret;
    ret = i2c_master_send(ssd1306_client, &ctrl, 1);
    if (ret < 0) return ret;
    ret = i2c_master_recv(ssd1306_client, &status, 1);
    return (ret == 1) ? status : -EIO;
}

/* ========== OLED 初始化 & 刷新 ========== */

static const u8 init_cmds[] = {
    0xAE,        /* Display OFF */
    0xD5, 0x80,  /* Set osc freq */
    0xA8, 0x3F,  /* MUX ratio = 64 */
    0xD3, 0x00,  /* Display offset = 0 */
    0x40,        /* Start line = 0 */
    0x8D, 0x14,  /* Charge pump ON */
    0x20, 0x00,  /* Horizontal addressing */
    0xA1,        /* Segment remap */
    0xC8,        /* COM scan remap */
    0xDA, 0x12,  /* COM pins */
    0x81, 0xCF,  /* Contrast */
    0xD9, 0xF1,  /* Pre-charge */
    0xDB, 0x40,  /* VCOMH */
    0xA4,        /* Resume to RAM */
    0xA6,        /* Normal (not inverted) */
    0x2E,        /* Deactivate scroll */
};

static int ssd1306_init_display(void)
{
    int ret;
    ret = ssd1306_write_cmds(init_cmds, sizeof(init_cmds));
    if (ret) return ret;
    ssd1306_write_cmd(0xAF);  /* Display ON */
    return 0;
}

/* 清空帧缓冲 */
static void fb_clear(void)
{
    memset(fb, 0, FB_SIZE);
}

/* 在 (x, page) 处写一个 5x7 字符 */
static void fb_putchar(int x, int page, char c)
{
    int i;
    int idx;
    if (c < 32 || c > 127) c = '?';
    idx = c - 32;
    for (i = 0; i < 5 && (x + i) < OLED_WIDTH; i++)
        fb[page * OLED_WIDTH + x + i] = font5x7[idx][i];
}

/* 在指定 page 写字符串 */
static void fb_puts(int x, int page, const char *s)
{
    while (*s && x < OLED_WIDTH - 5) {
        fb_putchar(x, page, *s);
        x += 6;  /* 5px char + 1px gap */
        s++;
    }
}

/* 把帧缓冲刷到 OLED */
static int ssd1306_flush(void)
{
    int page, ret;
    for (page = 0; page < OLED_PAGES; page++) {
        ret = ssd1306_write_page(page, fb + page * OLED_WIDTH, OLED_WIDTH);
        if (ret) return ret;
    }
    return 0;
}

/* ========== sysfs ========== */

static struct kobject *ssd1306_kobj;

static ssize_t status_show(struct kobject *kobj, struct kobj_attribute *attr,
                           char *buf)
{
    int st = ssd1306_read_status();
    if (st < 0)
        return sprintf(buf, "read error: %d\n", st);
    return sprintf(buf, "0x%02X\n", st);
}

/* echo "Hello" > /sys/kernel/ssd1306/text */
static ssize_t text_store(struct kobject *kobj, struct kobj_attribute *attr,
                          const char *buf, size_t count)
{
    fb_clear();
    fb_puts(0, 1, buf);            /* page 1 = 第 8-15 行 */
    ssd1306_flush();
    return count;
}

static ssize_t cmd_store(struct kobject *kobj, struct kobj_attribute *attr,
                         const char *buf, size_t count)
{
    int ret;
    u32 val;
    ret = kstrtou32(buf, 0, &val);
    if (ret) return ret;
    if (val > 0xFF) return -EINVAL;
    ret = ssd1306_write_cmd((u8)val);
    return ret ? ret : count;
}

/* 每行最多 21 个 5x7 字符 */
#define LINE_CHARS 21

/* echo xxx > /sys/kernel/ssd1306/line0  — 第 0 行 */
/* echo xxx > /sys/kernel/ssd1306/line1  — 第 1 行 */
/* ... 共 8 行 */
static ssize_t line0_store(struct kobject *k, struct kobj_attribute *a,
                           const char *b, size_t n)
{ fb_puts(0, 0, b); ssd1306_flush(); return n; }
static ssize_t line1_store(struct kobject *k, struct kobj_attribute *a,
                           const char *b, size_t n)
{ fb_puts(0, 1, b); ssd1306_flush(); return n; }
static ssize_t line2_store(struct kobject *k, struct kobj_attribute *a,
                           const char *b, size_t n)
{ fb_puts(0, 2, b); ssd1306_flush(); return n; }
static ssize_t line3_store(struct kobject *k, struct kobj_attribute *a,
                           const char *b, size_t n)
{ fb_puts(0, 3, b); ssd1306_flush(); return n; }
static ssize_t line4_store(struct kobject *k, struct kobj_attribute *a,
                           const char *b, size_t n)
{ fb_puts(0, 4, b); ssd1306_flush(); return n; }
static ssize_t line5_store(struct kobject *k, struct kobj_attribute *a,
                           const char *b, size_t n)
{ fb_puts(0, 5, b); ssd1306_flush(); return n; }
static ssize_t line6_store(struct kobject *k, struct kobj_attribute *a,
                           const char *b, size_t n)
{ fb_puts(0, 6, b); ssd1306_flush(); return n; }
static ssize_t line7_store(struct kobject *k, struct kobj_attribute *a,
                           const char *b, size_t n)
{ fb_puts(0, 7, b); ssd1306_flush(); return n; }

static struct kobj_attribute status_attr = __ATTR(status, 0444, status_show, NULL);
static struct kobj_attribute cmd_attr    = __ATTR(cmd,    0220, NULL, cmd_store);
static struct kobj_attribute text_attr   = __ATTR(text,   0220, NULL, text_store);
static struct kobj_attribute line0_attr  = __ATTR(line0,  0220, NULL, line0_store);
static struct kobj_attribute line1_attr  = __ATTR(line1,  0220, NULL, line1_store);
static struct kobj_attribute line2_attr  = __ATTR(line2,  0220, NULL, line2_store);
static struct kobj_attribute line3_attr  = __ATTR(line3,  0220, NULL, line3_store);
static struct kobj_attribute line4_attr  = __ATTR(line4,  0220, NULL, line4_store);
static struct kobj_attribute line5_attr  = __ATTR(line5,  0220, NULL, line5_store);
static struct kobj_attribute line6_attr  = __ATTR(line6,  0220, NULL, line6_store);
static struct kobj_attribute line7_attr  = __ATTR(line7,  0220, NULL, line7_store);

static struct attribute *ssd1306_attrs[] = {
    &status_attr.attr, &cmd_attr.attr, &text_attr.attr,
    &line0_attr.attr,  &line1_attr.attr, &line2_attr.attr, &line3_attr.attr,
    &line4_attr.attr,  &line5_attr.attr, &line6_attr.attr, &line7_attr.attr,
    NULL,
};
static struct attribute_group ssd1306_attr_group = { .attrs = ssd1306_attrs };

/* ========== probe / remove ========== */

static int ssd1306_probe(struct i2c_client *client,
                         const struct i2c_device_id *id)
{
    int ret;

    ssd1306_client = client;
    pr_info("ssd1306: probed on bus %s, addr 0x%02X\n",
            client->adapter->name, client->addr);

    /* 分配帧缓冲 */
    fb = kzalloc(FB_SIZE, GFP_KERNEL);
    if (!fb) return -ENOMEM;

    /* 初始化 OLED */
    ret = ssd1306_init_display();
    if (ret) { pr_err("ssd1306: init failed %d\n", ret); goto err_fb; }

    /* 清屏 */
    fb_clear();
    ssd1306_flush();

    /* 显示开机信息 */
    fb_puts(0, 2, "Hello Linux!");
    fb_puts(0, 4, "SSD1306 Ready");
    ssd1306_flush();

    /* 创建 sysfs */
    ssd1306_kobj = kobject_create_and_add("ssd1306", kernel_kobj);
    if (!ssd1306_kobj) { ret = -ENOMEM; goto err_fb; }
    ret = sysfs_create_group(ssd1306_kobj, &ssd1306_attr_group);
    if (ret) { kobject_put(ssd1306_kobj); goto err_fb; }

    pr_info("ssd1306: ready! echo xxx > /sys/kernel/ssd1306/line0\n");
    return 0;

err_fb:
    kfree(fb);
    return ret;
}

static int ssd1306_remove(struct i2c_client *client)
{
    /* 清屏并关闭显示 */
    fb_clear();
    ssd1306_flush();
    ssd1306_write_cmd(0xAE);

    sysfs_remove_group(ssd1306_kobj, &ssd1306_attr_group);
    kobject_put(ssd1306_kobj);
    kfree(fb);
    pr_info("ssd1306: removed\n");
    return 0;
}

/* ========== 匹配表 ========== */

static const struct of_device_id ssd1306_of_match[] = {
    { .compatible = "hxl,ssd1306" },
    {},
};
MODULE_DEVICE_TABLE(of, ssd1306_of_match);

static const struct i2c_device_id ssd1306_id[] = {
    { "ssd1306", 0 },
    {},
};
MODULE_DEVICE_TABLE(i2c, ssd1306_id);

static struct i2c_driver ssd1306_driver = {
    .driver = {
        .name           = "ssd1306",
        .owner          = THIS_MODULE,
        .of_match_table = ssd1306_of_match,
    },
    .probe    = ssd1306_probe,
    .remove   = ssd1306_remove,
    .id_table = ssd1306_id,
};

module_i2c_driver(ssd1306_driver);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("hxl");
