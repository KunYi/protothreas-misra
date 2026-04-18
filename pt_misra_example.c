/**
 * @file    pt_misra_example.c
 * @brief   Usage examples for pt_misra.h on STM32H7 Bootloader
 *
 * This file demonstrates the three most common protothread patterns
 * in a bootloader context:
 *   1. Simple polling loop (e.g. waiting for host UART command)
 *   2. Child thread spawn (e.g. erase + program flash)
 *   3. Semaphore-based producer/consumer (e.g. DMA ring buffer)
 *
 * Compile check (GCC Arm):
 *   arm-none-eabi-gcc -std=c11 -Wall -Wextra -Wpedantic \
 *       -mcpu=cortex-m7 -mthumb -Os \
 *       -c pt_misra_example.c -o pt_misra_example.o
 *
 * NOTE: HAL stubs are declared inline below so the file compiles
 *       stand-alone. Replace with your actual BSP calls.
 */

#include "pt_misra.h"
#include <stdint.h>
#include <stdio.h>
#include <stdbool.h>

/* ------------------------------------------------------------------ */
/* HAL stubs — replace with real BSP in your project                  */
/* ------------------------------------------------------------------ */
static bool     uart_byte_ready(void)    { printf("uart ready\r\n"); return false; }
static uint8_t  uart_read_byte(void)     { printf("Reading UART byte\r\n"); return 0U; }
static bool     flash_erase_done(void)   { return false; }
static bool     flash_prog_done(void)    { return false; }
static void     flash_start_erase(uint32_t addr) { (void)addr; }
static void     flash_start_prog(uint32_t addr, const uint8_t *buf, uint32_t len)
                { (void)addr; (void)buf; (void)len; }

/* ------------------------------------------------------------------ */
/* Example 1 — Simple wait loop                                        */
/* Bootloader waits for the first valid command byte on UART.         */
/* ------------------------------------------------------------------ */

/**
 * @brief  Receive one command byte; block until available.
 * @param  pt       Protothread control block.
 * @param  out_cmd  Output: received byte.
 * @return pt_state_t
 */
PT_THREAD(uart_recv_cmd(pt_t *pt, uint8_t *out_cmd))
{
    PT_BEGIN(pt);

    PT_WAIT_UNTIL(pt, uart_byte_ready());
    *out_cmd = uart_read_byte();

    PT_END(pt);
}

/* ------------------------------------------------------------------ */
/* Example 2 — Child thread spawn                                      */
/* Erase a flash sector then program it; each step is non-blocking.   */
/* ------------------------------------------------------------------ */

static pt_t child_erase_pt;
static pt_t child_prog_pt;

/** @brief Erase one flash sector (non-blocking). */
PT_THREAD(flash_erase_sector(pt_t *pt, uint32_t addr))
{
    PT_BEGIN(pt);

    flash_start_erase(addr);
    PT_WAIT_UNTIL(pt, flash_erase_done());

    PT_END(pt);
}

/** @brief Program a buffer into flash (non-blocking). */
PT_THREAD(flash_program_buf(pt_t *pt, uint32_t addr,
                             const uint8_t *buf, uint32_t len))
{
    PT_BEGIN(pt);

    flash_start_prog(addr, buf, len);
    PT_WAIT_UNTIL(pt, flash_prog_done());

    PT_END(pt);
}

/**
 * @brief  Top-level update thread: erase then program.
 *         Demonstrates PT_SPAWN for sequential child tasks.
 */
PT_THREAD(bootloader_update(pt_t *pt,
                             uint32_t addr,
                             const uint8_t *buf,
                             uint32_t len))
{
    PT_BEGIN(pt);

    PT_SPAWN(pt, &child_erase_pt,
             flash_erase_sector(&child_erase_pt, addr));

    PT_SPAWN(pt, &child_prog_pt,
             flash_program_buf(&child_prog_pt, addr, buf, len));

    PT_END(pt);
}

/* ------------------------------------------------------------------ */
/* Example 3 — Semaphore-based producer/consumer                       */
/* DMA fills a buffer; consumer processes it.                         */
/* Mirrors the classic bounded-buffer example from the original        */
/* protothreads paper, adapted for bootloader use.                    */
/* ------------------------------------------------------------------ */

#define RING_SIZE  (4U)

static uint8_t    ring_buf[RING_SIZE];
static uint8_t    ring_head = 0U;
static uint8_t    ring_tail = 0U;
static pt_sem_t   sem_empty;   /* slots available for DMA to fill  */
static pt_sem_t   sem_full;    /* slots containing new data         */
static pt_sem_t   sem_mutex;   /* mutual exclusion on ring indices  */

static pt_t       prod_pt;
static pt_t       cons_pt;

/** @brief Producer: simulate DMA byte-by-byte fill. */
PT_THREAD(dma_producer(pt_t *pt))
{
    PT_BEGIN(pt);

    PT_SEM_WAIT(pt, &sem_empty);
    PT_SEM_WAIT(pt, &sem_mutex);

    ring_buf[ring_head] = uart_read_byte();   /* pretend DMA gave us a byte */
    ring_head = (uint8_t)((ring_head + 1U) % RING_SIZE);

    PT_SEM_SIGNAL_MAX(&sem_mutex, 1U);
    PT_SEM_SIGNAL_MAX(&sem_full, RING_SIZE);
    printf("Produced byte: %u\n",
           ring_buf[(uint8_t)(((uint32_t)ring_head + RING_SIZE - 1U) % RING_SIZE)]);
    PT_END(pt);
}

/** @brief Consumer: process bytes from ring buffer. */
PT_THREAD(ring_consumer(pt_t *pt, uint8_t *out))
{
    PT_BEGIN(pt);

    PT_SEM_WAIT(pt, &sem_full);
    PT_SEM_WAIT(pt, &sem_mutex);

    *out     = ring_buf[ring_tail];
    ring_tail = (uint8_t)((ring_tail + 1U) % RING_SIZE);

    PT_SEM_SIGNAL_MAX(&sem_mutex, 1U);
    PT_SEM_SIGNAL_MAX(&sem_empty, RING_SIZE);
    printf("Consumed byte: %u\n", *out);
    PT_END(pt);
}

/* ------------------------------------------------------------------ */
/* Main scheduler loop — call from your bootloader's main()           */
/* ------------------------------------------------------------------ */

/**
 * @brief  Minimal round-robin scheduler.
 *         In a real bootloader you would call this from main() or
 *         from a SysTick handler, depending on your timing model.
 */
// void bootloader_run(void)
int main(void)
{
    static pt_t    update_pt;
    static pt_t    recv_pt;
    static uint8_t cmd         = 0U;
    static uint8_t payload[64];
    static uint8_t consumed    = 0U;

    /* One-time init */
    PT_INIT(&update_pt);
    PT_INIT(&recv_pt);
    PT_INIT(&prod_pt);
    PT_INIT(&cons_pt);

    PT_SEM_INIT(&sem_empty, RING_SIZE);
    PT_SEM_INIT(&sem_full,  0U);
    PT_SEM_INIT(&sem_mutex, 1U);

    /* Round-robin loop — never blocks the CPU */
    for (;;)
    {
        (void)PT_SCHEDULE(uart_recv_cmd(&recv_pt, &cmd));
        (void)PT_SCHEDULE(bootloader_update(&update_pt,
                                             0x08040000UL,   /* flash addr */
                                             payload,
                                             sizeof(payload)));
        (void)PT_SCHEDULE(dma_producer(&prod_pt));
        (void)PT_SCHEDULE(ring_consumer(&cons_pt, &consumed));
    }
    return 0;
}
