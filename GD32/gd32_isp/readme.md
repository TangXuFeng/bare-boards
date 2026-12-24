# gd32_isp

面向 GD32（如 GD32VW553）的轻量级串口 ISP 命令行工具，用于在无闭源图形工具依赖的环境下完成芯片内存/Flash 的**读取、写入与跳转执行**，适合裸机开发与 SRAM 跳板调试工作流。

---

## 功能概览

* **read**：从指定起始地址读取指定长度的数据并保存到本地文件。
* **write**：将本地二进制文件写入目标地址（Flash 或 SRAM），可选写入前擦除（`-erase`）。
* **run**：让目标芯片从指定地址开始执行代码。

---

## 命令用法

```text
Usage:
  gd32_isp read  [-device name] [-addr addr] [-len len]  [-file name] [-baud n]
  gd32_isp write [-device name] [-addr addr] [-file name] [-erase]     [-baud n]
  gd32_isp run   [-device name] [-addr addr] [-baud n]
```

### 子命令

| 子命令 | 说明 |
| :--- | :--- |
| `read` | 从芯片指定地址读取数据并导出为二进制文件 |
| `write` | 将本地二进制文件下载到芯片指定地址 |
| `run` | 跳转到芯片指定地址并开始执行 |

### 参数说明

| 参数 | 适用子命令 | 说明 |
| :--- | :--- | :--- |
| `-device name` | `read` / `write` / `run` | 串口设备名，如 `/dev/ttyUSB0` |
| `-addr addr` | `read` / `write` / `run` | 目标起始地址（支持十六进制，如 `0x08000000`、`0x20008000`） |
| `-len len` | `read` | 读取字节长度，如 `256` |
| `-file name` | `read` / `write` | 本地输出或输入的二进制文件路径 |
| `-erase` | `write` | 写入前执行擦除（通常用于 Flash 烧录） |
| `-baud n` | `read` / `write` / `run` | 串口波特率（若省略则使用工具默认值） |

---

## 使用示例

### 1. 读取 Flash 或 SRAM 内容

```bash
# 读取 Flash 起始 256 字节
gd32_isp read -device /dev/ttyUSB0 -addr 0x08000000 -len 256 -file readback.bin

# 指定波特率读取 SRAM
gd32_isp read -device /dev/ttyUSB0 -addr 0x20008000 -len 256 -file sram_dump.bin -baud 57600
```

### 2. 烧录并运行 Flash 程序

```bash
# 擦除并写入 Flash
gd32_isp write -device /dev/ttyUSB0 -addr 0x08000000 -file build/firmware.bin -erase

# 从 Flash 启动运行
gd32_isp run -device /dev/ttyUSB0 -addr 0x08000000
```

### 3. 下载并运行 SRAM 跳板程序

适合快速验证时钟门控、GPIO 与裸寄存器驱动，无需反复擦写 Flash：

```bash
# 写入 SRAM（不加 -erase）
gd32_isp write -device /dev/ttyUSB0 -addr 0x20008000 -file build/firmware_ram.bin

# 跳转到 SRAM 入口执行
gd32_isp run -device /dev/ttyUSB0 -addr 0x20008000
```

---

## 与 Makefile 集成示例

将 `gd32_isp` 安装到 `PATH` 后，可直接在 `Makefile` 中调用：

```makefile
ISP      ?= gd32_isp
PORT     ?= /dev/ttyUSB0
ADDR     ?= 0x08000000
RAM_ADDR ?= 0x20008000
READ_LEN ?= 256

flash: build/firmware.bin
	$(ISP) write -device $(PORT) -addr $(ADDR) -file "$(abspath $<)" -erase

run:
	$(ISP) run -device $(PORT) -addr $(ADDR)

flash-ram: build/firmware_ram.bin
	$(ISP) write -device $(PORT) -addr $(RAM_ADDR) -file "$(abspath $<)"

run-ram: flash-ram
	$(ISP) run -device $(PORT) -addr $(RAM_ADDR)

read:
	$(ISP) read -device $(PORT) -addr $(ADDR) -len $(READ_LEN) -file build/readback.bin
```

---

## 注意事项

* 执行 `run` 后，芯片 Bootloader 会退出 ISP 命令循环并将控制权交给目标程序；后续若需重新使用 `gd32_isp`，需重新复位并进入 ISP 模式。
* 往 SRAM 下载运行前，请确保链接脚本中的起始地址与 `-addr` 参数一致（例如均为 `0x20008000`）。
* 若串口无响应，请确认设备权限、接线（TX/RX 交叉）、Boot 引脚电平以及 `-baud` 设置是否正确。