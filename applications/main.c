/*
 * Copyright (c) 2006-2026, RT-Thread Development Team
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Change Logs:
 * Date           Author       Notes
 * 2026-12-11     RT-Thread    first version
 */

#include <rtthread.h>
#include "stm32f1xx_hal.h"

/*
 * 默认接线：PA0/PA1/PA2 -> 限流电阻 -> LED -> GND，高电平点亮。
 * 若硬件接法不同，只需修改这里的端口、引脚和有效电平。
 */
#define LED_GPIO_PORT             GPIOA
#define LED_GPIO_CLK_ENABLE()     __HAL_RCC_GPIOA_CLK_ENABLE()
#define LED1_PIN                  GPIO_PIN_0
#define LED2_PIN                  GPIO_PIN_1
#define LED3_PIN                  GPIO_PIN_2
#define LED_ACTIVE_STATE          GPIO_PIN_SET
#define LED_INACTIVE_STATE        GPIO_PIN_RESET

#define LED_COUNT                 3
#define DEMO_STACK_SIZE           512
#define DEMO_PRIORITY             23
#define DEMO_TIMESLICE            10

#define LED1                      0
#define LED2                      1
#define LED3                      2

static const rt_uint16_t led_pins[LED_COUNT] =
{
    LED1_PIN, LED2_PIN, LED3_PIN
};

/* 所有实验复用静态线程对象，适配当前工程的 RT_USING_NOHEAP 配置。 */
static struct rt_thread demo_threads[LED_COUNT];
ALIGN(RT_ALIGN_SIZE)
static char demo_stacks[LED_COUNT][DEMO_STACK_SIZE];
static struct rt_semaphore demo_sem;
static struct rt_mutex demo_mutex;
static rt_bool_t demo_started = RT_FALSE;

static void led_write(rt_uint32_t led, rt_bool_t on)
{
    HAL_GPIO_WritePin(LED_GPIO_PORT, led_pins[led],
                      on ? LED_ACTIVE_STATE : LED_INACTIVE_STATE);
}

static void led_all_off(void)
{
    rt_uint32_t i;

    for (i = 0; i < LED_COUNT; i++)
    {
        led_write(i, RT_FALSE);
    }
}

static void led_hw_init(void)
{
    GPIO_InitTypeDef gpio_init = {0};

    LED_GPIO_CLK_ENABLE();

    gpio_init.Pin = LED1_PIN | LED2_PIN | LED3_PIN;
    gpio_init.Mode = GPIO_MODE_OUTPUT_PP;
    gpio_init.Pull = GPIO_NOPULL;
    gpio_init.Speed = GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_Init(LED_GPIO_PORT, &gpio_init);

    led_all_off();
}

static void demo_start_thread(rt_uint32_t index,
                              const char *name,
                              void (*entry)(void *parameter),
                              void *parameter,
                              rt_uint8_t priority,
                              rt_uint32_t timeslice)
{
    rt_thread_init(&demo_threads[index], name, entry, parameter,
                   demo_stacks[index], sizeof(demo_stacks[index]),
                   priority, timeslice);
    rt_thread_startup(&demo_threads[index]);
}

static rt_bool_t demo_begin(const char *name)
{
    if (demo_started)
    {
        rt_kprintf("A demo is running. Reset the board before switching.\n");
        return RT_FALSE;
    }

    demo_started = RT_TRUE;
    led_all_off();
    rt_kprintf("\nStart %s. Press RESET to select another demo.\n", name);
    return RT_TRUE;
}

int led_help(void)
{
    rt_kprintf("\nRT-Thread Nano LED kernel demos\n");
    rt_kprintf("Wiring: PA0/PA1/PA2 -> resistor -> LED -> GND\n");
    rt_kprintf("Run one demo, then reset before selecting another:\n");
    rt_kprintf("  led_thread : independent blinking and thread exit\n");
    rt_kprintf("  led_slice  : equal-priority round-robin scheduling\n");
    rt_kprintf("  led_sem    : producer/consumer synchronization\n");
    rt_kprintf("  led_mutex  : mutually exclusive LED patterns\n");
    rt_kprintf("Use list_thread, list_sem and list_mutex to inspect objects.\n");
    return RT_EOK;
}
MSH_CMD_EXPORT(led_help, show LED kernel demo help);

/* 实验 1：两个周期线程持续运行，第三个线程完成指定次数后自动退出。 */
struct blink_config
{
    rt_uint32_t led;
    rt_uint32_t delay_ms;
    rt_uint32_t cycles; /* 0 表示持续运行。 */
};

static struct blink_config blink_configs[LED_COUNT] =
{
    {LED1, 200, 0},
    {LED2, 500, 0},
    {LED3, 100, 5}
};

static void blink_entry(void *parameter)
{
    struct blink_config *config = (struct blink_config *)parameter;
    rt_uint32_t count = 0;

    while ((config->cycles == 0) || (count < config->cycles))
    {
        led_write(config->led, RT_TRUE);
        rt_thread_mdelay(config->delay_ms);
        led_write(config->led, RT_FALSE);
        rt_thread_mdelay(config->delay_ms);
        count++;
    }

    rt_kprintf("LED%d thread exits; the other threads continue.\n",
               (int)config->led + 1);
}

int led_thread(void)
{
    if (!demo_begin("thread management"))
    {
        return -RT_EBUSY;
    }

    rt_kprintf("LED1: 200 ms, LED2: 500 ms, LED3: five cycles then exit.\n");
    demo_start_thread(LED1, "led1", blink_entry, &blink_configs[LED1],
                      DEMO_PRIORITY + 1, DEMO_TIMESLICE);
    demo_start_thread(LED2, "led2", blink_entry, &blink_configs[LED2],
                      DEMO_PRIORITY + 2, DEMO_TIMESLICE);
    demo_start_thread(LED3, "led3", blink_entry, &blink_configs[LED3],
                      DEMO_PRIORITY, DEMO_TIMESLICE);
    return RT_EOK;
}
MSH_CMD_EXPORT(led_thread, demonstrate static threads and delays);

/* 实验 2：两个线程不延时，LED 状态直接显示当前正在运行的线程。 */
static void timeslice_entry(void *parameter)
{
    rt_ubase_t self = (rt_ubase_t)parameter;
    rt_ubase_t other = (self == LED1) ? LED2 : LED1;

    while (1)
    {
        led_write(self, RT_TRUE);
        led_write(other, RT_FALSE);
    }
}

int led_slice(void)
{
    if (!demo_begin("round-robin scheduling"))
    {
        return -RT_EBUSY;
    }

    rt_kprintf("LED1 on: thread 1 runs for 100 ticks.\n");
    rt_kprintf("LED2 on: thread 2 runs for 50 ticks; both use priority %d.\n",
               DEMO_PRIORITY);
    demo_start_thread(LED1, "slice1", timeslice_entry, (void *)LED1,
                      DEMO_PRIORITY, 100);
    demo_start_thread(LED2, "slice2", timeslice_entry, (void *)LED2,
                      DEMO_PRIORITY, 50);
    return RT_EOK;
}
MSH_CMD_EXPORT(led_slice, demonstrate equal-priority time slices);

/* 实验 3：LED3 亮表示消费者阻塞等待；LED1 发事件，LED2 响应事件。 */
static void sem_producer_entry(void *parameter)
{
    while (1)
    {
        led_write(LED1, RT_TRUE);
        rt_sem_release(&demo_sem);
        rt_thread_mdelay(100);
        led_write(LED1, RT_FALSE);
        rt_thread_mdelay(400);
    }
}

static void sem_consumer_entry(void *parameter)
{
    while (1)
    {
        led_write(LED3, RT_TRUE);
        if (rt_sem_take(&demo_sem, RT_WAITING_FOREVER) != RT_EOK)
        {
            return;
        }

        led_write(LED3, RT_FALSE);
        led_write(LED2, RT_TRUE);
        rt_thread_mdelay(200);
        led_write(LED2, RT_FALSE);
    }
}

int led_sem(void)
{
    if (!demo_begin("semaphore synchronization"))
    {
        return -RT_EBUSY;
    }

    rt_sem_init(&demo_sem, "ledsem", 0, RT_IPC_FLAG_FIFO);
    rt_kprintf("LED1: producer, LED2: consumer, LED3: consumer waiting.\n");

    /* 消费者优先级更高，获得信号量后会立即抢占生产者。 */
    demo_start_thread(0, "consume", sem_consumer_entry, RT_NULL,
                      DEMO_PRIORITY, DEMO_TIMESLICE);
    demo_start_thread(1, "produce", sem_producer_entry, RT_NULL,
                      DEMO_PRIORITY + 1, DEMO_TIMESLICE);
    return RT_EOK;
}
MSH_CMD_EXPORT(led_sem, demonstrate semaphore synchronization);

/* 实验 4：互斥量保证两个 GPIO 的组合状态不会被另一线程中途改写。 */
static void mutex_pattern_entry(void *parameter)
{
    rt_ubase_t active_led = (rt_ubase_t)parameter;

    while (1)
    {
        if (rt_mutex_take(&demo_mutex, RT_WAITING_FOREVER) != RT_EOK)
        {
            return;
        }

        led_write(LED3, RT_TRUE); /* 临界区指示。 */
        led_write(LED1, active_led == LED1 ? RT_TRUE : RT_FALSE);
        led_write(LED2, active_led == LED2 ? RT_TRUE : RT_FALSE);

        /* 仅用于放慢组合状态的更新过程，便于观察互斥效果。 */
        rt_thread_mdelay(300);

        led_write(LED3, RT_FALSE);
        rt_mutex_release(&demo_mutex);
        rt_thread_mdelay(50);
    }
}

int led_mutex(void)
{
    if (!demo_begin("mutex synchronization"))
    {
        return -RT_EBUSY;
    }

    rt_mutex_init(&demo_mutex, "ledmtx", RT_IPC_FLAG_FIFO);
    rt_kprintf("LED1/LED2 alternate without mixed patterns; LED3: lock held.\n");
    demo_start_thread(0, "mutex1", mutex_pattern_entry, (void *)LED1,
                      DEMO_PRIORITY, DEMO_TIMESLICE);
    demo_start_thread(1, "mutex2", mutex_pattern_entry, (void *)LED2,
                      DEMO_PRIORITY, DEMO_TIMESLICE);
    return RT_EOK;
}
MSH_CMD_EXPORT(led_mutex, demonstrate mutex-protected LED patterns);

int main(void)
{
    led_hw_init();
    led_help();
    return RT_EOK;
}
