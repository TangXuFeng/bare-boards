#include <stdint.h>

/* 仅保留 PB2 点灯用到的寄存器（按你前面确认的 RCU_BASE = 0x40023800, AHB1EN = +0x30） */
#define RCU_AHB1EN (*(volatile uint32_t*)0x40023830u)
#define GPIOB_BASE 0x40020400u

#define GPIO_CTL(b) (*(volatile uint32_t*)((b) + 0x00u))
#define GPIO_OMODE(b) (*(volatile uint32_t*)((b) + 0x04u))
#define GPIO_OSPD(b) (*(volatile uint32_t*)((b) + 0x08u))
#define GPIO_PUD(b) (*(volatile uint32_t*)((b) + 0x0Cu))
#define GPIO_OCTL(b) (*(volatile uint32_t*)((b) + 0x14u))
#define GPIO_BOP(b) (*(volatile uint32_t*)((b) + 0x18u))

#define RCU_PBEN (1u << 1)
#define PB2_MASK (1u << 2)
#define PB2_CTL_SHIFT 4u
#define PB2_CTL_MASK (3u << PB2_CTL_SHIFT)
#define PB2_PUD_SHIFT 4u
#define PB2_PUD_MASK (3u << PB2_PUD_SHIFT)

/* 若你的 GPIO_CTL 输出编码不是 1（比如 01b=输出），按 gd32vw55x_gpio.h 改这里 */
#define GPIO_MODE_OUT_VAL 1u

static inline void delay_cycles(volatile uint32_t n)
{
    while (n--) {
        __asm__ volatile("nop");
    }
}

void c_entry(void)
{
    /* 1. 开 GPIOB 时钟 + 读回一次做总线同步，避免紧跟写 GPIOB 触发异常 */
    RCU_AHB1EN |= RCU_PBEN;
    (void)RCU_AHB1EN;

    /* 2. PB2 推挽输出、无上下拉、输出模式 */
    GPIO_OMODE(GPIOB_BASE) &= ~PB2_MASK;
    GPIO_PUD(GPIOB_BASE) &= ~PB2_PUD_MASK;

    uint32_t ctl = GPIO_CTL(GPIOB_BASE);
    ctl = (ctl & ~PB2_CTL_MASK) | (GPIO_MODE_OUT_VAL << PB2_CTL_SHIFT);
    GPIO_CTL(GPIOB_BASE) = ctl;

    /* 3. 先置初始电平（低电平点亮/高电平点亮视你硬件接法而定） */
    GPIO_BOP(GPIOB_BASE) = (1u << (2u + 16u)); /* 清 PB2 -> 0 */

    while (1) {
        /* 用 BOP 原子置位/清零，比 OCTL ^= 更少依赖读-改-写 */
        GPIO_BOP(GPIOB_BASE) = PB2_MASK; /* PB2 = 1 */
        delay_cycles(0x300000u);
        GPIO_BOP(GPIOB_BASE) = (1u << (2u + 16u)); /* PB2 = 0 */
        delay_cycles(0x300000u);
    }
}
