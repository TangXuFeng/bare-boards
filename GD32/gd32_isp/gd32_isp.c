#define _DEFAULT_SOURCE
#define _POSIX_C_SOURCE 200809L

#include <errno.h>
#include <fcntl.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/select.h>
#include <termios.h>
#include <unistd.h>

#define ACK 0x79
#define NACK 0x1F

#define CMD_GET 0x00
#define CMD_GET_ID 0x02
#define CMD_READ_MEM 0x11
#define CMD_GO 0x21
#define CMD_WRITE_MEM 0x31
#define CMD_ERASE 0x43
#define CMD_EXT_ERASE 0x44

typedef enum {
    OP_NONE = 0,
    OP_READ,
    OP_WRITE,
    OP_RUN
} op_mode_t;

typedef struct {
    int fd;
    uint8_t bl_version;
    uint8_t cmds[64];
    size_t cmd_count;
    bool has_cmd_erase;
    bool has_cmd_ext_erase;
} isp_ctx_t;

static speed_t baud_to_speed(int baud)
{
    switch (baud) {
    case 9600:
        return B9600;
    case 19200:
        return B19200;
    case 38400:
        return B38400;
    case 57600:
        return B57600;
    case 115200:
        return B115200;
    case 230400:
        return B230400;
    case 460800:
        return B460800;
    case 921600:
        return B921600;
    default:
        return B115200;
    }
}

static int serial_open(const char* path, int baud)
{
    int fd = open(path, O_RDWR | O_NOCTTY | O_NONBLOCK);
    if (fd < 0) {
        perror("open serial");
        return -1;
    }

    int flags = fcntl(fd, F_GETFL, 0);
    if (flags >= 0) {
        fcntl(fd, F_SETFL, flags & ~O_NONBLOCK);
    }

    struct termios tty;
    memset(&tty, 0, sizeof(tty));
    if (tcgetattr(fd, &tty) != 0) {
        perror("tcgetattr");
        close(fd);
        return -1;
    }

    speed_t spd = baud_to_speed(baud);
    cfsetispeed(&tty, spd);
    cfsetospeed(&tty, spd);

    /* 8E1, raw mode */
    tty.c_cflag &= ~(CSIZE | PARODD | CSTOPB);
#ifdef CRTSCTS
    tty.c_cflag &= ~CRTSCTS;
#endif
    tty.c_cflag |= (CS8 | PARENB | CLOCAL | CREAD);

    tty.c_iflag &= ~(IGNBRK | BRKINT | PARMRK | ISTRIP | INLCR | IGNCR | ICRNL | IXON | IXOFF | IXANY);
    tty.c_iflag |= INPCK;

    tty.c_lflag &= ~(ICANON | ECHO | ECHOE | ECHOK | ECHONL | ISIG | IEXTEN);
    tty.c_oflag &= ~OPOST;

    tty.c_cc[VMIN] = 0;
    tty.c_cc[VTIME] = 1;

    tcflush(fd, TCIOFLUSH);
    if (tcsetattr(fd, TCSANOW, &tty) != 0) {
        perror("tcsetattr");
        close(fd);
        return -1;
    }
    return fd;
}

static ssize_t write_all(int fd, const uint8_t* buf, size_t len)
{
    size_t off = 0;
    while (off < len) {
        ssize_t n = write(fd, buf + off, len - off);
        if (n < 0) {
            if (errno == EINTR)
                continue;
            perror("write");
            return -1;
        }
        if (n == 0)
            break;
        off += (size_t)n;
    }
    return (ssize_t)off;
}

static ssize_t read_exact_timeout(int fd, uint8_t* buf, size_t len, int timeout_ms)
{
    size_t off = 0;
    while (off < len) {
        fd_set rfds;
        FD_ZERO(&rfds);
        FD_SET(fd, &rfds);

        struct timeval tv;
        tv.tv_sec = timeout_ms / 1000;
        tv.tv_usec = (timeout_ms % 1000) * 1000;

        int ret = select(fd + 1, &rfds, NULL, NULL, &tv);
        if (ret < 0) {
            if (errno == EINTR)
                continue;
            perror("select");
            return -1;
        }
        if (ret == 0)
            return (ssize_t)off;

        ssize_t n = read(fd, buf + off, len - off);
        if (n < 0) {
            if (errno == EINTR)
                continue;
            perror("read");
            return -1;
        }
        if (n == 0)
            break;
        off += (size_t)n;
    }
    return (ssize_t)off;
}

static int wait_ack(int fd, int timeout_ms, const char* stage)
{
    uint8_t b = 0;
    ssize_t n = read_exact_timeout(fd, &b, 1, timeout_ms);
    if (n != 1) {
        fprintf(stderr, "[%s] timeout waiting for ACK/NACK\n", stage);
        return -1;
    }
    if (b == ACK)
        return 0;
    if (b == NACK) {
        fprintf(stderr, "[%s] received NACK (0x1F)\n", stage);
        return -2;
    }
    fprintf(stderr, "[%s] unexpected byte: 0x%02X\n", stage, b);
    return -3;
}

static uint8_t xor_bytes(const uint8_t* data, size_t len)
{
    uint8_t x = 0;
    for (size_t i = 0; i < len; i++)
        x ^= data[i];
    return x;
}

static int send_cmd(isp_ctx_t* ctx, uint8_t cmd, int timeout_ms, const char* name)
{
    uint8_t pkt[2] = { cmd, (uint8_t)(~cmd) };
    tcflush(ctx->fd, TCIFLUSH);
    if (write_all(ctx->fd, pkt, sizeof(pkt)) != (ssize_t)sizeof(pkt))
        return -1;
    return wait_ack(ctx->fd, timeout_ms, name);
}

static int send_addr(isp_ctx_t* ctx, uint32_t addr, int timeout_ms, const char* name)
{
    uint8_t pkt[5] = {
        (uint8_t)((addr >> 24) & 0xFF),
        (uint8_t)((addr >> 16) & 0xFF),
        (uint8_t)((addr >> 8) & 0xFF),
        (uint8_t)(addr & 0xFF),
        0
    };
    pkt[4] = xor_bytes(pkt, 4);
    if (write_all(ctx->fd, pkt, sizeof(pkt)) != (ssize_t)sizeof(pkt))
        return -1;
    return wait_ack(ctx->fd, timeout_ms, name);
}

static int isp_handshake_probe(isp_ctx_t* ctx)
{
    uint8_t sync = 0x7F;
    uint8_t resp = 0;

    tcflush(ctx->fd, TCIOFLUSH);
    if (write_all(ctx->fd, &sync, 1) != 1)
        return -1;

    ssize_t n = read_exact_timeout(ctx->fd, &resp, 1, 500);
    if (n == 1) {
        if (resp == ACK) {
            printf("Handshake OK (0x79, first sync).\n");
            return 0;
        }
        if (resp == NACK) {
            fprintf(stderr, "[handshake] got 0x1F (possibly already synced); probing CMD_GET...\n");
            return 1;
        }
        fprintf(stderr, "[handshake] unexpected byte: 0x%02X\n", resp);
    }

    /* 0x7F 无返回：发 0x00, 0x00, 0xFF 尝试冲刷/对齐状态机 */
    uint8_t recovery[3] = { 0x00, 0x00, 0xFF };
    fprintf(stderr, "[handshake] no reply to 0x7F, sending 0x00 0x00 0xFF...\n");
    if (write_all(ctx->fd, recovery, sizeof(recovery)) != (ssize_t)sizeof(recovery))
        return -1;

    /* 吸收可能返回的 NACK/残留，避免污染后续 CMD_GET */
    uint8_t drain[8];
    (void)read_exact_timeout(ctx->fd, drain, sizeof(drain), 120);
    tcflush(ctx->fd, TCIFLUSH);
    return 1;
}

static int isp_get_info(isp_ctx_t* ctx)
{
    if (send_cmd(ctx, CMD_GET, 500, "CMD_GET") != 0)
        return -1;

    uint8_t n_byte = 0;
    if (read_exact_timeout(ctx->fd, &n_byte, 1, 500) != 1)
        return -1;

    size_t total_len = (size_t)n_byte + 1;
    if (total_len == 0 || total_len > sizeof(ctx->cmds) + 1)
        return -1;

    uint8_t buf[128];
    if (read_exact_timeout(ctx->fd, buf, total_len, 500) != (ssize_t)total_len)
        return -1;

    ctx->bl_version = buf[0];
    ctx->cmd_count = total_len - 1;
    for (size_t i = 0; i < ctx->cmd_count; i++) {
        uint8_t c = buf[1 + i];
        ctx->cmds[i] = c;
        if (c == CMD_ERASE)
            ctx->has_cmd_erase = true;
        else if (c == CMD_EXT_ERASE)
            ctx->has_cmd_ext_erase = true;
    }
    return wait_ack(ctx->fd, 500, "CMD_GET_END");
}

static int isp_read_mem(isp_ctx_t* ctx, uint32_t addr, uint8_t* out, size_t len)
{
    size_t off = 0;
    while (off < len) {
        size_t chunk = len - off;
        if (chunk > 256)
            chunk = 256;

        if (send_cmd(ctx, CMD_READ_MEM, 500, "CMD_READ_MEM") != 0)
            return -1;
        if (send_addr(ctx, addr + (uint32_t)off, 500, "READ_ADDR") != 0)
            return -1;

        uint8_t n_byte = (uint8_t)(chunk - 1);
        uint8_t n_pkt[2] = { n_byte, (uint8_t)(~n_byte) };
        if (write_all(ctx->fd, n_pkt, 2) != 2)
            return -1;
        if (wait_ack(ctx->fd, 500, "READ_LEN") != 0)
            return -1;

        if (read_exact_timeout(ctx->fd, out + off, chunk, 1000) != (ssize_t)chunk) {
            fprintf(stderr, "[READ_MEM] timeout at 0x%08X\n", addr + (uint32_t)off);
            return -1;
        }
        off += chunk;
    }
    return 0;
}
#define FLASH_BASE_ADDR 0x08000000u
#define FLASH_PAGE_SIZE 4096u

static int isp_erase_range(isp_ctx_t* ctx, uint32_t addr, size_t len)
{
    if (len == 0)
        return 0;

    /* 若不是写入 Flash 区域（例如写入 SRAM 0x2000xxxx），直接跳过擦除 */
    if (addr < FLASH_BASE_ADDR) {
        printf("Address 0x%08X is below Flash base, skipping erase.\n", addr);
        return 0;
    }

    uint32_t start_off = addr - FLASH_BASE_ADDR;
    uint32_t end_off = start_off + (uint32_t)len - 1u;
    uint32_t start_page = start_off / FLASH_PAGE_SIZE;
    uint32_t end_page = end_off / FLASH_PAGE_SIZE;
    uint32_t num_pages = end_page - start_page + 1u;

    printf("Erasing %u page(s) (4KB): page %u .. %u (0x%08X .. 0x%08X)\n",
        num_pages, start_page, end_page,
        FLASH_BASE_ADDR + start_page * FLASH_PAGE_SIZE,
        FLASH_BASE_ADDR + (end_page + 1u) * FLASH_PAGE_SIZE - 1u);

    if (ctx->has_cmd_ext_erase) {
        /* CMD_EXT_ERASE (0x44): [N_H, N_L, P0_H, P0_L, ..., XOR] */
        if (send_cmd(ctx, CMD_EXT_ERASE, 500, "CMD_EXT_ERASE") != 0)
            return -1;

        uint32_t n = num_pages - 1u;
        size_t pkt_len = 2 + (size_t)num_pages * 2 + 1;
        uint8_t* pkt = malloc(pkt_len);
        if (!pkt) {
            perror("malloc");
            return -1;
        }

        pkt[0] = (uint8_t)((n >> 8) & 0xFF);
        pkt[1] = (uint8_t)(n & 0xFF);
        for (uint32_t i = 0; i < num_pages; i++) {
            uint32_t p = start_page + i;
            pkt[2 + i * 2] = (uint8_t)((p >> 8) & 0xFF);
            pkt[2 + i * 2 + 1] = (uint8_t)(p & 0xFF);
        }
        pkt[pkt_len - 1] = xor_bytes(pkt, pkt_len - 1);

        int rc = 0;
        if (write_all(ctx->fd, pkt, pkt_len) != (ssize_t)pkt_len)
            rc = -1;
        else
            rc = wait_ack(ctx->fd, 10000, "EXT_ERASE_PAGES");

        free(pkt);
        return rc;
    }

    if (ctx->has_cmd_erase) {
        /* CMD_ERASE (0x43): [N, P0, P1, ..., XOR] */
        if (end_page > 255u || num_pages > 256u) {
            fprintf(stderr, "[ERASE] page index out of 8-bit range for CMD_ERASE\n");
            return -1;
        }
        if (send_cmd(ctx, CMD_ERASE, 500, "CMD_ERASE") != 0)
            return -1;

        size_t pkt_len = 1 + (size_t)num_pages + 1;
        uint8_t* pkt = malloc(pkt_len);
        if (!pkt) {
            perror("malloc");
            return -1;
        }

        pkt[0] = (uint8_t)(num_pages - 1u);
        for (uint32_t i = 0; i < num_pages; i++) {
            pkt[1 + i] = (uint8_t)(start_page + i);
        }
        pkt[pkt_len - 1] = xor_bytes(pkt, pkt_len - 1);

        int rc = 0;
        if (write_all(ctx->fd, pkt, pkt_len) != (ssize_t)pkt_len)
            rc = -1;
        else
            rc = wait_ack(ctx->fd, 10000, "ERASE_PAGES");

        free(pkt);
        return rc;
    }

    fprintf(stderr, "Bootloader does not advertise CMD_ERASE or CMD_EXT_ERASE.\n");
    return -1;
}

static int isp_erase_all(isp_ctx_t* ctx)
{
    if (ctx->has_cmd_ext_erase) {
        if (send_cmd(ctx, CMD_EXT_ERASE, 500, "CMD_EXT_ERASE") != 0)
            return -1;
        uint8_t pkt[3] = { 0xFF, 0xFF, 0x00 };
        if (write_all(ctx->fd, pkt, 3) != 3)
            return -1;
        return wait_ack(ctx->fd, 10000, "EXT_ERASE_ALL");
    }
    if (send_cmd(ctx, CMD_ERASE, 500, "CMD_ERASE") != 0)
        return -1;
    uint8_t pkt[2] = { 0xFF, 0x00 };
    if (write_all(ctx->fd, pkt, 2) != 2)
        return -1;
    return wait_ack(ctx->fd, 10000, "ERASE_ALL");
}

static int isp_write_mem(isp_ctx_t* ctx, uint32_t addr, const uint8_t* data, size_t len)
{
    if (addr % 4 != 0) {
        fprintf(stderr, "[WRITE_MEM] addr 0x%08X not 4-byte aligned\n", addr);
        return -1;
    }
    size_t off = 0;
    while (off < len) {
        size_t chunk = len - off;
        if (chunk > 256)
            chunk = 256;

        size_t aligned_len = (chunk + 3) & ~(size_t)3;
        if (aligned_len > 256)
            aligned_len = 256;

        uint8_t pkt[260];
        pkt[0] = (uint8_t)(aligned_len - 1);
        memcpy(&pkt[1], data + off, chunk);
        for (size_t i = chunk; i < aligned_len; i++)
            pkt[1 + i] = 0xFF;
        pkt[1 + aligned_len] = xor_bytes(pkt, 1 + aligned_len);

        if (send_cmd(ctx, CMD_WRITE_MEM, 500, "CMD_WRITE_MEM") != 0)
            return -1;
        if (send_addr(ctx, addr + (uint32_t)off, 500, "WRITE_ADDR") != 0)
            return -1;
        if (write_all(ctx->fd, pkt, 2 + aligned_len) != (ssize_t)(2 + aligned_len))
            return -1;
        if (wait_ack(ctx->fd, 2000, "WRITE_DATA") != 0)
            return -1;

        off += chunk;
        printf("\rWriting: %zu / %zu bytes", off, len);
        fflush(stdout);
    }
    printf("\n");
    return 0;
}

static int isp_go(isp_ctx_t* ctx, uint32_t addr)
{
    if (send_cmd(ctx, CMD_GO, 500, "CMD_GO") != 0)
        return -1;
    return send_addr(ctx, addr, 1000, "GO_ADDR");
}

static uint8_t* read_file(const char* path, size_t* out_len)
{
    FILE* fp = fopen(path, "rb");
    if (!fp) {
        perror("fopen");
        return NULL;
    }
    if (fseek(fp, 0, SEEK_END) != 0) {
        fclose(fp);
        return NULL;
    }
    long sz = ftell(fp);
    if (sz <= 0) {
        fclose(fp);
        return NULL;
    }
    rewind(fp);

    uint8_t* buf = malloc((size_t)sz);
    if (!buf) {
        fclose(fp);
        return NULL;
    }
    if (fread(buf, 1, (size_t)sz, fp) != (size_t)sz) {
        free(buf);
        fclose(fp);
        return NULL;
    }
    fclose(fp);
    *out_len = (size_t)sz;
    return buf;
}

static int write_file(const char* path, const uint8_t* buf, size_t len)
{
    FILE* fp = fopen(path, "wb");
    if (!fp) {
        perror("fopen");
        return -1;
    }
    size_t n = fwrite(buf, 1, len, fp);
    fclose(fp);
    return (n == len) ? 0 : -1;
}

static void print_usage(const char* prog)
{
    fprintf(stderr,
        "Usage:\n"
        "  %s read  [-device name] [-addr addr] [-len len]  [-file name] [-baud n]\n"
        "  %s write [-device name] [-addr addr] [-file name] [-erase]     [-baud n]\n"
        "  %s run   [-device name] [-addr addr] [-baud n]\n",
        prog, prog, prog);
}

int main(int argc, char** argv)
{
    if (argc < 2) {
        print_usage(argv[0]);
        return 1;
    }

    op_mode_t op = OP_NONE;
    if (strcmp(argv[1], "read") == 0)
        op = OP_READ;
    else if (strcmp(argv[1], "write") == 0)
        op = OP_WRITE;
    else if (strcmp(argv[1], "run") == 0)
        op = OP_RUN;
    else {
        print_usage(argv[0]);
        return 1;
    }

    const char* device = "/dev/ttyUSB0";
    const char* file = NULL;
    uint32_t addr = 0x08000000;
    size_t len = 0;
    int baud = 115200;
    bool do_erase = false;

    for (int i = 2; i < argc; i++) {
        if (strcmp(argv[i], "-device") == 0 && i + 1 < argc) {
            device = argv[++i];
        } else if (strcmp(argv[i], "-addr") == 0 && i + 1 < argc) {
            addr = (uint32_t)strtoul(argv[++i], NULL, 0);
        } else if (strcmp(argv[i], "-len") == 0 && i + 1 < argc) {
            len = (size_t)strtoul(argv[++i], NULL, 0);
        } else if (strcmp(argv[i], "-file") == 0 && i + 1 < argc) {
            file = argv[++i];
        } else if (strcmp(argv[i], "-baud") == 0 && i + 1 < argc) {
            baud = atoi(argv[++i]);
        } else if (strcmp(argv[i], "-erase") == 0) {
            do_erase = true;
        } else {
            fprintf(stderr, "Unknown or incomplete option: %s\n", argv[i]);
            print_usage(argv[0]);
            return 1;
        }
    }

    isp_ctx_t ctx;
    memset(&ctx, 0, sizeof(ctx));
    ctx.fd = serial_open(device, baud);
    if (ctx.fd < 0)
        return 1;

    int rc = 1;
    int hs = isp_handshake_probe(&ctx);
    if (hs < 0)
        goto cleanup;

    if (isp_get_info(&ctx) != 0) {
        fprintf(stderr, "CMD_GET failed (check BOOT0=1, reset, parity 8E1, wiring).\n");
        goto cleanup;
    }
    if (hs == 1) {
        printf("CMD_GET succeeded after 0x1F (session was already synced).\n");
    }

    if (op == OP_READ) {
        if (len == 0) {
            fprintf(stderr, "read requires -len <bytes>\n");
            goto cleanup;
        }
        uint8_t* buf = malloc(len);
        if (!buf) {
            perror("malloc");
            goto cleanup;
        }
        if (isp_read_mem(&ctx, addr, buf, len) != 0) {
            free(buf);
            goto cleanup;
        }
        if (file) {
            if (write_file(file, buf, len) != 0) {
                free(buf);
                goto cleanup;
            }
            printf("Read %zu bytes from 0x%08X -> %s\n", len, addr, file);
        } else {
            for (size_t i = 0; i < len; i++) {
                if (i % 16 == 0)
                    printf("0x%08X: ", addr + (uint32_t)i);
                printf("%02X ", buf[i]);
                if (i % 16 == 15 || i + 1 == len)
                    printf("\n");
            }
        }
        free(buf);
    } else if (op == OP_WRITE) {
        if (!file) {
            fprintf(stderr, "write requires -file <name>\n");
            goto cleanup;
        }
        size_t bin_len = 0;
        uint8_t* bin = read_file(file, &bin_len);
        if (!bin)
            goto cleanup;

        if (do_erase) {
            if (isp_erase_range(&ctx, addr, bin_len) != 0) {
                free(bin);
                goto cleanup;
            }
        }

        printf("Writing %zu bytes to 0x%08X...\n", bin_len, addr);
        if (isp_write_mem(&ctx, addr, bin, bin_len) != 0) {
            free(bin);
            goto cleanup;
        }
        free(bin);
        printf("Write OK.\n");
    } else if (op == OP_RUN) {
        printf("Jumping to 0x%08X...\n", addr);
        if (isp_go(&ctx, addr) != 0)
            goto cleanup;
        printf("Go OK.\n");
    }

    rc = 0;
cleanup:
    close(ctx.fd);
    return rc;
}
