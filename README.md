# i.MX6ULL Linux BSP 项目

基于正点原子 i.MX6ULL Mini eMMC 开发板，独立构建完整 Linux BSP 系统，涵盖驱动开发、设备树修改、Buildroot 构建、系统部署。

## 环境

| 组件 | 版本 |
|---|---|
| SoC | NXP i.MX6ULL (Cortex-A7) |
| 内核 | 4.1.15 (NXP BSP) |
| 交叉编译器 | Linaro GCC 4.9.4 (arm-linux-gnueabihf) |
| 构建系统 | Buildroot 2024.02 |
| C 库 | uClibc-ng |
| 根文件系统 | busybox + ext4 |

## 项目结构

```
imx6ull-bsp/
├── drivers/
│   ├── ssd1306/          I2C OLED 驱动 (ssd1306 + sysfs 文字显示)
│   ├── key_irq/          中断驱动 (上半部 + workqueue 下半部)
│   ├── platform_demo/    platform driver 框架演示
│   └── custom_led/       字符设备 + sysfs + 定时器 LED 驱动
├── dts/
│   └── dts-changes.md    设备树修改记录
├── buildroot/
│   └── config-summary.md Buildroot 配置要点
└── docs/
    └── learning-log.md   学习笔记
```

## 已完成的驱动

### 1. SSD1306 OLED (I2C)
- **框架**: `i2c_driver` + `kobject` sysfs
- **功能**: 初始化 OLED、帧缓冲、5x7 字体渲染、8 行独立控制
- **使用**:
  ```bash
  echo "Hello" > /sys/kernel/ssd1306/line2
  cat /sys/kernel/ssd1306/status
  ```
- **验证**: 逻辑分析仪抓取 I2C 波形，解码出 0x3C 地址 + 命令/数据字节

### 2. key_irq (中断 + 工作队列)
- **框架**: `platform_driver` + `request_irq` + `work_struct`
- **功能**: 按键触发中断 → 上半部关中断调度 work → 下半部消抖翻转 LED
- **验证**: `/proc/interrupts` 确认中断注册，按键触发 LED 翻转

### 3. platform_demo (platform 框架)
- 演示 `platform_driver` / `platform_device` 匹配机制
- 手动注册 device (不依赖 DTS) 触发 probe

### 4. custom_led (字符设备 + sysfs + 定时器)
- **框架**: `cdev` + `kobject` + `timer_list`
- **功能**: `/sys/kernel/custom_led/` 控制 LED 闪烁间隔
- 演示 `file_operations`、`copy_from_user`、定时器回调

## 系统启动流程

```
上电 → BootROM → U-Boot → zImage + DTB → Buildroot rootfs → init (busybox)
```

## DTS 修改

基于 `imx6ull-14x14-evk.dts`，修改内容见 `dts/dts-changes.md`：
- 添加 `key_test` 节点 (key-gpios + led-gpios)
- 配置 pinctrl_gpio_keys、pinctrl_gpio_leds
- 添加 `ssd1306@3c` 节点 (compatible + reg)

## 部署

```bash
# eMMC 分区
mmcblk1p1 (FAT 128MB)  ← zImage + DTB
mmcblk1p2 (ext4 7.2GB)  ← Buildroot rootfs

# U-Boot 手动启动
setenv bootargs 'console=ttymxc0,115200 root=/dev/mmcblk1p2 rootwait rw'
fatload mmc 0:1 80800000 zImage
fatload mmc 0:1 83000000 imx6ull-14x14-emmc-4.3-480x272-c.dtb
bootz 80800000 - 83000000
```

## 踩坑记录

1. **glibc 兼容性**: Buildroot 2024.02 的 glibc 不兼容内核 4.1.15 → 改用 uClibc-ng
2. **sshd 启动慢**: 嵌入式缺熵源 → 启用 haveged 守护进程
3. **dd 分区溢出**: SD 卡 32GB 往 eMMC 7.2GB 写 → 必须加 `count=` 限制
4. **大文件 nc 传输**: .ko 几 KB 的脚本传 60MB rootfs 超时 → 加大等待时间

## 技能覆盖

- Linux 驱动模型: `platform_driver`, `i2c_driver`, `cdev`
- 中断子系统: `request_irq`, 上下半部 (`workqueue`)
- 设备树: `compatible`, `pinctrl`, `reg`, `of_get_named_gpio`
- sysfs: `kobject`, `device_attribute`, `__ATTR`
- 构建系统: Buildroot 配置、交叉编译、uClibc-ng
- 调试: 逻辑分析仪 I2C 解码、`/proc/interrupts`、`dmesg`
- 部署: U-Boot 手动启动、分区表操作、dd 烧录
