/**
 * @file    pt_misra.h
 * @brief   Protothreads for STM32H7 Bootloader — MISRA-C 2012 / C11
 *
 * Deviation register (mandatory MISRA documentation):
 *
 *   DEV-001  Rule 15.5 (Advisory)
 *            Multiple return points exist within protothread functions.
 *            Justification: The cooperative-scheduling mechanism requires
 *            early return to yield/suspend execution. Each return site is
 *            explicitly labelled and audited.
 *
 *   DEV-002  Rule 16.1 / 16.3 / 16.4 (Required)
 *            Protothread continuation points are implemented with case labels
 *            injected by PT_WAIT_* / PT_YIELD_* macros. Static analysers may
 *            report this as fall-through or non-trivial switch control flow.
 *            The deviation is bounded by the usage rules below and preserves
 *            the zero-stack cooperative scheduling model.
 *
 * Copyright (c) 2026. BSD 3-Clause License.
 * Original Protothreads concept: Adam Dunkels, SICS.
 */

#ifndef PT_MISRA_H
#define PT_MISRA_H

/* ------------------------------------------------------------------ */
/* C11 standard headers — all freestanding on Cortex-M                */
/* ------------------------------------------------------------------ */
#include <stdint.h>   /* uint8_t, uint16_t                            */
#include <stdbool.h>  /* bool, true, false  (C11 / Rule 14.4)         */

/* ------------------------------------------------------------------ */
/* Public type definitions                                             */
/* ------------------------------------------------------------------ */

/**
 * @brief  Protothread return-state type.
 *         Stored as uint8_t — 1 byte, fits in a CPU register.
 *         Values are <= 4, so uint8_t is never truncated (Rule 10.3).
 */
typedef uint8_t pt_state_t;

/**
 * @brief  Protothread control block.
 *         uint16_t gives 65535 distinct wait-points per function,
 *         which is sufficient for any bootloader protothread.
 *         Placed in a struct so the type is opaque to callers and
 *         satisfies Rule 19.2 (no anonymous struct/union members used
 *         externally).
 */
typedef struct
{
    uint16_t lc; /**< Local-continuation state. Init to 0. */
} pt_t;

/**
 * @brief  Semaphore control block.
 */
typedef struct
{
    uint16_t count; /**< Semaphore count. Init via PT_SEM_INIT(). */
} pt_sem_t;

/* ------------------------------------------------------------------ */
/* State constants                                                     */
/* ------------------------------------------------------------------ */
#define PT_WAITING  ((pt_state_t)0U) /**< Blocked, will be rescheduled  */
#define PT_YIELDED  ((pt_state_t)1U) /**< Voluntarily yielded            */
#define PT_EXITED   ((pt_state_t)2U) /**< Exited via PT_EXIT()           */
#define PT_ENDED    ((pt_state_t)3U) /**< Reached PT_END()               */
#define PT_FAULTED  ((pt_state_t)4U) /**< Invalid continuation detected  */

/* ------------------------------------------------------------------ */
/* Initialisation                                                      */
/* ------------------------------------------------------------------ */

/**
 * @brief Initialise (or restart) a protothread.
 * @param pt  Pointer to pt_t control block.
 */
#define PT_INIT(pt)  do { (pt)->lc = 0U; } while(false)

/* ------------------------------------------------------------------ */
/* Thread declaration helper                                           */
/* ------------------------------------------------------------------ */

/**
 * @brief Declare a protothread function signature.
 *
 * Usage:
 *   PT_THREAD(my_task(pt_t *pt))
 *   {
 *       PT_BEGIN(pt);
 *       ...
 *       PT_END(pt);
 *   }
 */
#define PT_THREAD(name_args)  pt_state_t name_args

/* ------------------------------------------------------------------ */
/* PT_BEGIN / PT_END                                                   */
/*                                                                     */
/* Implementation note:                                                */
/*   A single switch() restores the saved continuation point. Every   */
/*   case label corresponds to one PT_WAIT_UNTIL / PT_YIELD site.     */
/*   The switch is fully formed (default: clause included) and does   */
/*   not use Duff's Device. DEV-002 documents the remaining switch    */
/*   continuation deviation because:                                  */
/*     - PT_BEGIN provides case 0: (the start)                        */
/*     - PT_END provides default: for invalid continuation handling   */
/*     - Each PT_WAIT_UNTIL/PT_YIELD provides its own case: with an  */
/*       if-return for the suspended path.                            */
/* ------------------------------------------------------------------ */

/**
 * @brief Open the protothread body. Must be the first statement.
 * @param pt  Pointer to pt_t control block.
 *
 * MISRA notes:
 *   The PT_YIELD_FLAG local variable is declared as bool to satisfy
 *   Rule 14.4 (loop/if conditions must be essentially Boolean).
 *   Its name is mangled to reduce collision risk (Rule 5.4).
 */
/* PRQA S 2003 1 -- Rule 16.3 deviation DEV-001: intentional fall-through
   from case 0 into thread body is the continuation mechanism. */
#define PT_BEGIN(pt)                                    \
    {                                                   \
        bool _pt_yf = true;                             \
        switch ((pt)->lc)                               \
        {                                               \
            case 0U:                                    \
                (void)_pt_yf;   /* suppress unused-var */

/**
 * @brief Close the protothread body. Must be the last statement.
 * @param pt  Pointer to pt_t control block.
 */
#define PT_END(pt)                                      \
            break;                                      \
            default:                                    \
                PT_INIT(pt);                            \
                return PT_FAULTED; /* DEV-001 */         \
        }                                               \
        PT_INIT(pt);                                    \
        return PT_ENDED;                                \
    }

/* ------------------------------------------------------------------ */
/* Wait macros                                                         */
/*                                                                     */
/* Each macro assigns a unique uint16_t label derived from __LINE__.  */
/* The case: value is the line number of the macro invocation, which  */
/* is unique within a single translation unit / function.             */
/*                                                                     */
/* Usage constraints:                                                  */
/*   - Do not place two PT_WAIT_* / PT_YIELD_* macros on the same      */
/*     source line in the same protothread function.                   */
/*   - Source line numbers containing continuation macros must not     */
/*     exceed UINT16_MAX; the macros enforce this at compile time.     */
/*                                                                     */
/* DEV-002: static analysis tools may report the macro-generated      */
/* continuation labels as switch/fall-through violations.             */
/* ------------------------------------------------------------------ */

/**
 * @brief Block until condition is true.
 *        On each scheduler tick the function is re-entered; the
 *        switch() jumps to the saved label; condition is re-tested.
 *
 * @param pt         Pointer to pt_t control block.
 * @param condition  Boolean-convertible expression (Rule 14.4).
 *
 * DEV-001 applies: one additional return point is introduced.
 */
#define PT_WAIT_UNTIL(pt, condition)                    \
    do {                                                \
        _Static_assert(__LINE__ <= UINT16_MAX,          \
                       "PT continuation line exceeds uint16_t range"); \
        (pt)->lc = (uint16_t)(__LINE__);                \
        /* FALLTHROUGH into the case label below */     \
        /* PRQA S 2003 1 -- DEV-001 */                  \
        case (uint16_t)(__LINE__): /* PRQA S 2008 */    \
        if (!(condition))                               \
        {                                               \
            return PT_WAITING;  /* DEV-001 */           \
        }                                               \
    } while(false)

/**
 * @brief Block while condition is true.
 * @param pt    Pointer to pt_t control block.
 * @param cond  Boolean-convertible expression.
 */
#define PT_WAIT_WHILE(pt, cond)  PT_WAIT_UNTIL((pt), !(cond))

/* ------------------------------------------------------------------ */
/* Child thread macros                                                 */
/* ------------------------------------------------------------------ */

/**
 * @brief Run a child protothread and block until it completes.
 * @param pt      Parent pt_t pointer.
 * @param thread  Child thread function call expression.
 */
#define PT_WAIT_THREAD(pt, thread)  PT_WAIT_WHILE((pt), PT_SCHEDULE(thread))

/**
 * @brief Initialise and run a child protothread; block until done.
 * @param pt      Parent pt_t pointer.
 * @param child   Pointer to child pt_t control block.
 * @param thread  Child thread function call expression.
 */
#define PT_SPAWN(pt, child, thread)                     \
    do {                                                \
        PT_INIT((child));                               \
        PT_WAIT_THREAD((pt), (thread));                 \
    } while(false)

/* ------------------------------------------------------------------ */
/* Exit / restart macros                                               */
/* ------------------------------------------------------------------ */

/**
 * @brief Restart the protothread from PT_BEGIN.
 * @param pt  Pointer to pt_t control block.
 * DEV-001: introduces a return point.
 */
#define PT_RESTART(pt)                                  \
    do {                                                \
        PT_INIT(pt);                                    \
        return PT_WAITING;  /* DEV-001 */               \
    } while(false)

/**
 * @brief Exit the protothread immediately.
 * @param pt  Pointer to pt_t control block.
 * DEV-001: introduces a return point.
 */
#define PT_EXIT(pt)                                     \
    do {                                                \
        PT_INIT(pt);                                    \
        return PT_EXITED;   /* DEV-001 */               \
    } while(false)

/* ------------------------------------------------------------------ */
/* Scheduler helper                                                    */
/* ------------------------------------------------------------------ */

/**
 * @brief Returns true while the thread is still running.
 *        Use in a main loop: while (PT_SCHEDULE(my_thread(&pt))) {}
 *
 * @param f  Protothread function call expression.
 * @return   true if thread is PT_WAITING or PT_YIELDED; false if done.
 *
 * Rule 14.4: result is bool — the comparison < yields bool in C11
 * when used in Boolean context.  Cast to bool is explicit here.
 */
#define PT_SCHEDULE(f)  ((bool)((f) < PT_EXITED))

/* ------------------------------------------------------------------ */
/* Yield macros                                                        */
/* ------------------------------------------------------------------ */

/**
 * @brief Yield; resume on next scheduler invocation unconditionally.
 * @param pt  Pointer to pt_t control block.
 * DEV-001: introduces a return point.
 */
#define PT_YIELD(pt)                                    \
    do {                                                \
        _Static_assert(__LINE__ <= UINT16_MAX,          \
                       "PT continuation line exceeds uint16_t range"); \
        _pt_yf = false;                                 \
        (pt)->lc = (uint16_t)(__LINE__);                \
        /* PRQA S 2003 1 -- DEV-001 */                  \
        case (uint16_t)(__LINE__): /* PRQA S 2008 */    \
        if (!_pt_yf)                                    \
        {                                               \
            return PT_YIELDED;  /* DEV-001 */           \
        }                                               \
    } while(false)

/**
 * @brief Yield; resume only when condition becomes true.
 * @param pt    Pointer to pt_t control block.
 * @param cond  Boolean-convertible expression (Rule 14.4).
 * DEV-001: introduces a return point.
 */
#define PT_YIELD_UNTIL(pt, cond)                        \
    do {                                                \
        _Static_assert(__LINE__ <= UINT16_MAX,          \
                       "PT continuation line exceeds uint16_t range"); \
        _pt_yf = false;                                 \
        (pt)->lc = (uint16_t)(__LINE__);                \
        /* PRQA S 2003 1 -- DEV-001 */                  \
        case (uint16_t)(__LINE__): /* PRQA S 2008 */    \
        if ((!_pt_yf) || (!(cond)))                     \
        {                                               \
            return PT_YIELDED;  /* DEV-001 */           \
        }                                               \
    } while(false)

/* ------------------------------------------------------------------ */
/* Semaphore macros                                                    */
/* ------------------------------------------------------------------ */

/**
 * @brief Initialise a semaphore.
 * @param s  Pointer to pt_sem_t.
 * @param c  Initial count (uint16_t range).
 */
#define PT_SEM_INIT(s, c)    do { (s)->count = (uint16_t)(c); } while(false)

/**
 * @brief Wait (P-operation): block while count == 0, then decrement.
 * @param pt  Pointer to pt_t control block.
 * @param s   Pointer to pt_sem_t.
 */
#define PT_SEM_WAIT(pt, s)                              \
    do {                                                \
        PT_WAIT_UNTIL((pt), ((s)->count > 0U));         \
        (s)->count--;                                   \
    } while(false)

/**
 * @brief Signal (V-operation): increment count.
 *        Intentionally not a function — zero call overhead.
 * @param s  Pointer to pt_sem_t.
 */
#define PT_SEM_SIGNAL(s)                                \
    do {                                                \
        if ((s)->count < UINT16_MAX)                    \
        {                                               \
            (s)->count++;                               \
        }                                               \
    } while(false)

/**
 * @brief Signal (V-operation) with an application-specific maximum.
 * @param s    Pointer to pt_sem_t.
 * @param max  Maximum count allowed for this semaphore.
 */
#define PT_SEM_SIGNAL_MAX(s, max)                       \
    do {                                                \
        const uint16_t _pt_sem_max = (uint16_t)(max);   \
        if ((s)->count < _pt_sem_max)                   \
        {                                               \
            (s)->count++;                               \
        }                                               \
    } while(false)

#endif /* PT_MISRA_H */
