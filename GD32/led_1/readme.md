# GD32VW553 裸机点灯示例

基于 `GD32VW553` 的极简裸机工程：不依赖厂商 HAL/SPL，直接操作寄存器实现 **PB2 LED 闪烁**，并通过自定义串口 ISP 工具 `gd32_isp` 支持 **Flash 烧录** 与 **SRAM 跳板运行**。

---

## 硬件准备（拨码进入串口 ISP 模式）

1. 将开发板**拨码开关**切到 **串口 ISP（Bootloader）模式**。
2. 连接 USB 转串口到开发板 UART（TX/RX 交叉、共地），确认设备路径（默认 `/dev/ttyUSB0`）。
3. **复位**开发板，使其进入 ISP 等待状态。

---

## 构建与烧录

工程依赖 `riscv64-unknown-elf-` 工具链和 `gd32_isp` 命令行工具。

### 1. SRAM 跳板模式（推荐调试）

将程序链接到 `0x20008000` 并直接下载到 SRAM 运行，无需擦写 Flash：

```bash
make run-ram
```

等价于：

```bash
make ram         # 编译生成 build/gd32vw553_uart_cli_ram.bin
make flash-ram   # 写入 SRAM 0x20008000
make run         # 实际调用 gd32_isp run -addr 0x20008000
```

### 2. Flash 模式

将程序链接到 `0x08000000` 并烧录到 Flash：

```bash
make all         # 编译生成 build/gd32vw553_uart_cli.bin / .hex
make flash       # 写入 Flash 0x08000000
make run         # 跳转到 0x08000000 运行
```

> **提示**：执行 `run` 后芯片会退出 ISP 模式；若需重新烧录，请重新复位并进入 ISP 模式。

### 常用 Makefile 目标

| 目标 | 说明 |
| :--- | :--- |
| `make all` | 构建 Flash 版本（`linker.ld`，`0x08000000`） |
| `make ram` | 构建 SRAM 版本（`linker.ram.ld`，`0x20008000`） |
| `make flash` / `make run` | 烧录 Flash / 从 Flash 启动 |
| `make flash-ram` / `make run-ram` | 写入 SRAM / 写入并直接从 SRAM 运行 |
| `make read` | 回读 Flash 数据到 `build/readback.bin` |
| `make disasm` / `make disasm-ram` | 生成反汇编文件（`.lst`） |
| `make clean` | 清理 `build/` 目录 |

可通过环境变量覆盖默认参数，例如：

```bash
make run-ram PORT=/dev/ttyUSB1
```

---

## 预期现象

程序运行后，直接通过操作 `RCU_AHB1EN`（`0x40023830`）与 `GPIOB`（`0x40020400`）寄存器使能时钟并配置 **PB2** 为推挽输出，开发板上的 **PB2 LED** 会周期性闪烁。