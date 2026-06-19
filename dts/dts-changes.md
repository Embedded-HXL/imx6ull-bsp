# DTS 修改记录

基于 `arch/arm/boot/dts/imx6ull-14x14-evk.dts` (NXP i.MX6ULL EVK)

## 1. key_test 节点 (中断驱动)

```dts
key_test {
    compatible = "hxl,key-irq";
    key-gpios = <&gpio1 2 GPIO_ACTIVE_LOW>;
    pinctrl-names = "default";
    pinctrl-0 = <&pinctrl_gpio_keys>;
    led-gpios = <&gpio1 4 GPIO_ACTIVE_HIGH>;
};
```

## 2. ssd1306@3c 节点 (I2C OLED)

在 `&i2c1` 下添加:

```dts
ssd1306: ssd1306@3c {
    compatible = "hxl,ssd1306";
    reg = <0x3c>;
};
```

## 3. pinctrl 修改

```dts
/* GPIO 按键引脚 */
pinctrl_gpio_keys: gpio_keysgrp {
    fsl,pins = <
        MX6UL_PAD_GPIO1_IO02__GPIO1_IO02  0x1b0b0
    >;
};

/* GPIO LED 引脚 */
pinctrl_gpio_leds: ledsgrp {
    fsl,pins = <
        MX6UL_PAD_GPIO1_IO04__GPIO1_IO04  0x17059
    >;
};
```

## 4. I2C 总线状态

| 总线 | 引脚 | 片上设备 |
|---|---|---|
| I2C1 (i2c-0) | SCL=UART4_TX, SDA=UART4_RX | ES8388@0x11, WM8960@0x1a, AP3216C@0x1e |
| I2C2 (i2c-1) | SCL=UART5_TX, SDA=UART5_RX | WM8960@0x1a |
