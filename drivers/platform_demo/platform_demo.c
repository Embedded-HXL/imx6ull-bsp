/*
 * ============================================================================
 * Week 4 — Platform Device + Platform Driver 模型
 * 文件: ~/linux-driver-lab/week4/platform_demo.c
 *
 * 核心概念（面试必问）：
 *   Linux 设备模型三层：bus → driver → device
 *   platform bus 是一条虚拟总线，SOC 内部外设（UART/I2C/SPI/GPIO）都挂在上面
 *   platform_driver = 驱动的代码逻辑
 *   platform_device = 硬件资源描述（内存地址、中断号）
 *   两者在 platform bus 上通过 .name 或 .of_match_table 完成"匹配"
 *
 * 本驱动的设计思路：
 *   模拟一个"电源管理器"硬件，内部有一个 32 位控制寄存器
 *   - 寄存器值通过 sysfs 暴露（承接 Week 3 的 sysfs 知识）
 *   - probe 时"初始化硬件"，remove 时"关闭硬件"
 *   - 同时演示两种匹配方式：直接注册 device 和 设备树匹配
 *
 * 加载后检查：
 *   ls /sys/devices/platform/          — 看到 power_manager 设备
 *   ls /sys/devices/platform/power_manager/  — 自动生成的 sysfs 目录
 *   cat /sys/devices/platform/power_manager/ctrl_reg  — 读寄存器值
 *   echo 0x1234 > /sys/devices/platform/power_manager/ctrl_reg  — 写寄存器值
 * ============================================================================
 */

#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/platform_device.h>  /* platform_driver, platform_device */
#include <linux/of.h>               /* of_match_table, of_match_device */
#include <linux/slab.h>             /* devm_kzalloc */

/*
 * ============================================================================
 * 1. 定义驱动私有数据结构
 *
 * 每个驱动的 probe() 拿到的是 platform_device *pdev
 * 我们需要把驱动运行时数据挂在设备上，方便 remove() 时取回
 * 方法：platform_set_drvdata(pdev, priv)
 *        platform_get_drvdata(pdev) → priv
 * ============================================================================
 */

struct power_mgr_priv {
	void __iomem    *reg_base;      /* 寄存器基地址（ioremap 后的虚拟地址） */
	u32              ctrl_value;    /* 控制寄存器的当前值 */
	struct device   *dev;           /* 指向设备的 device 结构（方便用 dev_info） */
};

/*
 * ============================================================================
 * 2. sysfs 读写回调 — 把 Week 3 的知识融入 platform driver
 *
 * 这次我们用 device_attribute 而不是 kobj_attribute
 * device_attribute 自动绑定到设备的 sysfs 目录下
 * 回调函数签名略有不同：
 *   show:  ssize_t xxx_show(struct device *dev, struct device_attribute *attr, char *buf)
 *   store: ssize_t xxx_store(struct device *dev, struct device_attribute *attr,
 *                            const char *buf, size_t count)
 * ============================================================================
 */

/* cat /sys/devices/platform/power_manager/ctrl_reg */
static ssize_t ctrl_reg_show(struct device *dev, struct device_attribute *attr,
			     char *buf)
{
	/* 从设备私有数据中取出我们的结构体 */
	struct power_mgr_priv *priv = dev_get_drvdata(dev);

	return sprintf(buf, "0x%08X\n", priv->ctrl_value);
}

/* echo 0x1234 > /sys/devices/platform/power_manager/ctrl_reg */
static ssize_t ctrl_reg_store(struct device *dev, struct device_attribute *attr,
			      const char *buf, size_t count)
{
	struct power_mgr_priv *priv = dev_get_drvdata(dev);
	u32 val;

	if (kstrtou32(buf, 0, &val) != 0)
		return -EINVAL;

	priv->ctrl_value = val;
	dev_info(dev, "ctrl_reg updated to 0x%08X\n", val);
	return count;
}

/* 用 DEVICE_ATTR 宏（不是 Week 3 的 __ATTR） */
static DEVICE_ATTR(ctrl_reg, 0664, ctrl_reg_show, ctrl_reg_store);

/*
 * ============================================================================
 * 3. probe() — 驱动的入口函数
 *
 * 调用时机：platform bus 上匹配到 device 时
 * 参数 pdev 包含了硬件资源信息（reg 地址、中断号等）
 * 返回值：0 = 成功绑定，负值 = 绑定失败
 *
 * probe 的典型工作流水线：
 *   ① 获取硬件资源    → platform_get_resource()
 *   ② 申请内存区域    → devm_ioremap_resource()
 *   ③ 分配私有数据    → devm_kzalloc()
 *   ④ 初始化硬件      → 写寄存器、配置中断等
 *   ⑤ 暴露接口给用户  → device_create_file() 创建 sysfs 文件
 *   ⑥ 如果创建 /dev 节点 → 用 cdev + device_create()（这里先不涉及）
 * ============================================================================
 */

static int power_mgr_probe(struct platform_device *pdev)
{
	struct power_mgr_priv *priv;
	struct resource *res;
	int ret;

	dev_info(&pdev->dev, "power_mgr_probe() called — 驱动正在绑定设备\n");

	/*
	 * 步骤①+②: 用 devm 版本的函数，内核会自动管理内存释放
	 * platform_get_resource(pdev, IORESOURCE_MEM, 0)
	 *   — 从 device 中取第 0 个内存资源（reg = <...> 里定义的）
	 */
	res = platform_get_resource(pdev, IORESOURCE_MEM, 0);
	if (!res) {
		/*
		 * 如果没有定义 reg 资源，我们就当它是一个"纯虚拟设备"
		 * 不依赖硬件地址，仅作演示
		 */
		dev_info(&pdev->dev, "no MEM resource defined, using virtual mode\n");
	}

	/*
	 * 步骤③: 分配私有数据结构
	 * devm_kzalloc — 自动关联到 device，驱动卸载时自动 free
	 */
	priv = devm_kzalloc(&pdev->dev, sizeof(*priv), GFP_KERNEL);
	if (!priv)
		return -ENOMEM;

	priv->dev = &pdev->dev;
	priv->ctrl_value = 0x00000000;  /* 上电默认值 */

	/* 把私有数据绑定到设备上 */
	platform_set_drvdata(pdev, priv);

	/*
	 * 步骤⑤: 创建 sysfs 属性文件
	 * 效果：在 /sys/devices/platform/power_manager/ 下出现 ctrl_reg 文件
	 */
	ret = device_create_file(&pdev->dev, &dev_attr_ctrl_reg);
	if (ret) {
		dev_err(&pdev->dev, "device_create_file failed: %d\n", ret);
		return ret;
	}

	dev_info(&pdev->dev, "power_manager probed successfully\n");
	dev_info(&pdev->dev, "try: cat /sys/devices/platform/power_manager/ctrl_reg\n");

	return 0;
}

/*
 * ============================================================================
 * 4. remove() — 驱动的退出函数
 *
 * 调用时机：设备被移除 或 驱动模块被卸载时
 * 做 probe 的逆操作：释放资源、关闭硬件
 *
 * 注意：用了 devm_* 分配的资源不需要手动释放（内核自动处理）
 * 但 device_create_file 没有 devm 版本，需要手动 remove
 * ============================================================================
 */

static int power_mgr_remove(struct platform_device *pdev)
{
	struct power_mgr_priv *priv = platform_get_drvdata(pdev);

	dev_info(&pdev->dev, "power_mgr_remove() called — 驱动正在解绑\n");

	/* 删除 sysfs 文件 */
	device_remove_file(&pdev->dev, &dev_attr_ctrl_reg);

	dev_info(&pdev->dev, "ctrl_reg final value: 0x%08X\n", priv->ctrl_value);
	dev_info(&pdev->dev, "power_manager removed\n");

	return 0;
}

/*
 * ============================================================================
 * 5. 设备树匹配表
 *
 * 当设备树中有 compatible = "hxl,power-mgr-v1" 的节点时，
 * platform bus 会自动创建 platform_device，并用这张表匹配我们的驱动
 *
 * 格式：
 *   { .compatible = "厂商,设备名" },
 *   { /* sentinel */ }
 *
 * 面试常问："compatible 属性有什么用？"
 *   → 设备树节点和驱动的匹配依据，bus/match 函数会逐个比对
 * ============================================================================
 */

static const struct of_device_id power_mgr_of_match[] = {
	{ .compatible = "hxl,power-mgr-v1" },
	{ /* sentinel — 必须留空结束 */ }
};
MODULE_DEVICE_TABLE(of, power_mgr_of_match);  /* 让 modinfo 能看到 */

/*
 * ============================================================================
 * 6. platform_driver 结构体 — 把所有东西组装起来
 *
 * 字段说明：
 *   .driver.name = 名字，用于/sys/bus/platform/drivers/ 下的目录名
 *   .driver.of_match_table = 设备树匹配表
 *   .probe  = 设备插入时调用
 *   .remove = 设备移除时调用
 *   .driver.pm = 电源管理回调（suspend/resume），后面中断周讲
 * ============================================================================
 */

static struct platform_driver power_mgr_driver = {
	.driver = {
		.name           = "power_manager",
		.owner          = THIS_MODULE,
		.of_match_table = power_mgr_of_match,
	},
	.probe  = power_mgr_probe,
	.remove = power_mgr_remove,
};

/*
 * ============================================================================
 * 7. 演示用：手动注册一个 platform_device（不依赖设备树）
 *
 * 在真实硬件上，设备树会自动生成 platform_device
 * 在 PC/虚拟机上学驱动时，可以手动注册 device 来触发 probe
 * ============================================================================
 */

static struct platform_device *demo_pdev;

/*
 * 模块加载时的调用链：
 *   module_init → demo_platform_init()
 *     → platform_device_register()  创建 device，触发 bus 匹配
 *     → platform_driver_register()  注册 driver，再次扫描 bus
 *     → bus 匹配成功 → power_mgr_probe() 被调用
 */
static int __init demo_platform_init(void)
{
	int ret;

	pr_info("platform_demo: =========================================\n");
	pr_info("platform_demo: Week 4 — Platform Driver Demo\n");
	pr_info("platform_demo: =========================================\n");

	/*
	 * 方式一：手动注册一个 platform_device
	 * 这模拟了设备树告诉内核"有这个硬件"的效果
	 *
	 * platform_device_alloc + platform_device_add 两步
	 * 等价于 platform_device_register_simple
	 */
	demo_pdev = platform_device_register_simple("power_manager", -1, NULL, 0);
	if (IS_ERR(demo_pdev)) {
		pr_err("platform_demo: failed to register device\n");
		return PTR_ERR(demo_pdev);
	}
	pr_info("platform_demo: platform_device registered (name=%s)\n",
		demo_pdev->name);

	/*
	 * 方式二：注册 platform_driver
	 * module_platform_driver() 宏可以替代 module_init/module_exit
	 * 但为了教学清晰，我们手动调用
	 */
	ret = platform_driver_register(&power_mgr_driver);
	if (ret) {
		pr_err("platform_demo: failed to register driver\n");
		platform_device_unregister(demo_pdev);
		return ret;
	}
	pr_info("platform_demo: platform_driver registered\n");
	pr_info("platform_demo: now check /sys/devices/platform/power_manager/\n");

	return 0;
}

static void __exit demo_platform_exit(void)
{
	pr_info("platform_demo: unloading...\n");

	/*
	 * 卸载顺序：先删 driver，再删 device
	 * driver 移除时会调用每个绑定设备的 remove()
	 */
	platform_driver_unregister(&power_mgr_driver);
	platform_device_unregister(demo_pdev);

	pr_info("platform_demo: unloaded\n");
}

module_init(demo_platform_init);
module_exit(demo_platform_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("hxl");
MODULE_DESCRIPTION("Week 4 — Platform Device/Driver Model Demo");
