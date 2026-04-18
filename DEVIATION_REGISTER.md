# MISRA-C 2012 Deviation Register — pt_misra

| ID      | Rule        | Category  | Scope          | Justification |
|---------|-------------|-----------|----------------|---------------|
| DEV-001 | 15.5        | Advisory  | All PT macros  | Protothread cooperative-scheduling requires multiple return points to suspend, resume, exit, and report invalid continuation state. Each return site is labelled, audited, and bounded. |
| DEV-002 | 16.1 / 16.3 / 16.4 | Required  | `PT_BEGIN`, `PT_END`, `PT_WAIT_*`, `PT_YIELD_*` | Continuation points are implemented by storing a `uint16_t` source-line identifier and resuming through `case` labels injected by macros. This is intentional non-linear switch control flow and may be reported as fall-through or non-trivial switch structure by MISRA tools. Usage is bounded: continuation macros must not share one source line in the same protothread function, continuation macro line numbers must be `<= UINT16_MAX`, and the macros enforce the line-range limit at compile time. |

Duff's Device and computed goto from the original Protothreads library are not used.
The remaining Required-rule deviation is the macro-generated switch continuation
mechanism documented as DEV-002.
