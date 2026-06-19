# Buildroot 配置要点

## 关键配置

| 选项 | 值 | 原因 |
|---|---|---|
| Target Architecture | ARM (little endian) | i.MX6ULL = Cortex-A7 |
| Target Architecture Variant | cortex-A7 | |
| Target ABI | EABIhf | 硬浮点 |
| C library | uClibc-ng | 兼容 4.1.15 老内核 (glibc 会崩) |
| Filesystem | ext4 | 替代出厂 ext3 |
| Hostname | imx6ull | |
| Root password | 171611 | |

## 已启用的包

- busybox (基础 shell 工具)
- openssh (远程登录)
- i2c-tools (i2cdetect)
- strace (调试)
- haveged (熵加速，解决 sshd 启动慢)
- netcat (文件传输)

## 构建与部署

```bash
cd ~/buildroot
make menuconfig    # 配置
make               # 编译 (首次 ~30min)
# 产物: output/images/rootfs.ext2

# 部署到板子
dd if=rootfs.ext2 of=/dev/mmcblk1p2 bs=4M count=15
sync && reboot
```
