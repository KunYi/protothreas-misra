# pt_misra — MISRA-C 2012 Protothreads for MCU

Header-only cooperative threading library. C11. Zero ROM overhead until used.

## Files

| File                    | Description                                              |
|-------------------------|----------------------------------------------------------|
| `pt_misra.h`            | **The library.** Include this file only.                |
| `pt_misra_example.c`    | Annotated usage: UART, flash erase/program, semaphore.  |
| `DEVIATION_REGISTER.md` | MISRA formal deviation register.                        |
| `pt_misra_doc.docx`     | Full technical document (architecture, API, checklist). |

## Quick start

```c
#include "pt_misra.h"

static pt_t my_pt;

PT_THREAD(my_task(pt_t *pt))
{
    PT_BEGIN(pt);
    PT_WAIT_UNTIL(pt, some_flag == true);
    PT_END(pt);
}

/* In main(): */
PT_INIT(&my_pt);
while (PT_SCHEDULE(my_task(&my_pt))) { /* other work */ }
```

## Compiler flags (STM32H7, minimum size)

```
-std=c11 -Os -mcpu=cortex-m7 -mthumb -mfpu=fpv5-d16 -mfloat-abi=hard
-ffunction-sections -fdata-sections
-Wl,--gc-sections
```

## MISRA compliance summary

- **Required rules:** One documented deviation remains for the protothread
  switch-continuation mechanism. See `DEV-002`.
- **Advisory rule 15.5:** One accepted deviation (DEV-001) — multiple returns
  are inherent to the cooperative-scheduling mechanism. See `DEVIATION_REGISTER.md`.
- Duff's Device (`lc-switch.h`) and computed goto (`lc-addrlabels.h`) from the
  original library have been fully eliminated.
- Each `PT_WAIT_*` / `PT_YIELD_*` continuation macro must be on its own source
  line within a protothread function, and its line number must be `<= UINT16_MAX`.

## Original Source code
the code base on [Adam Dunkels' Protothreads](https://dunkels.com/adam/pt/)
