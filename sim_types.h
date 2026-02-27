/*
 * sim_types.h - Core data structures for the Interrupt & CPU Isolation Simulator
 *
 * BEGINNER GUIDE:
 * This file defines all the "objects" in our simulation:
 *   - CPU cores (the workers)
 *   - Virtual Machines (the tasks)
 *   - Interrupts (urgent signals that cores must handle)
 *   - The Interrupt Controller (decides which core handles which interrupt)
 *   - The Scheduler (decides which VM runs on which core)
 *   - Statistics (measures how well everything performs)
 */

#ifndef SIM_TYPES_H
#define SIM_TYPES_H

#include <stdint.h>
#include <stdbool.h>
#include <pthread.h>
#include <time.h>

/* ── Configuration Constants ────────────────────────────────────── */

#define MAX_CORES       8       /* Max simulated CPU cores              */
#define MAX_VMS         16      /* Max virtual machines                 */
#define MAX_VMS_PER_CORE 4      /* Max VMs sharing one core             */
#define MAX_INTERRUPTS  4096    /* Interrupt history buffer size        */
#define TIME_SLICE_US   1000    /* Scheduler time slice in microseconds */
#define SIM_DURATION_MS 3000    /* Default simulation duration in ms    */

/* ── Enumerations ───────────────────────────────────────────────── */

/*
 * Interrupt types — like different kinds of "hey, pay attention!" signals:
 *   TIMER   — periodic clock tick (like an alarm)
 *   IO      — a disk or network device needs attention
 *   IPI     — one core is poking another core ("Inter-Processor Interrupt")
 *   DEVICE  — generic hardware device interrupt
 */
typedef enum {
    IRQ_TIMER  = 0,
    IRQ_IO     = 1,
    IRQ_IPI    = 2,
    IRQ_DEVICE = 3,
    IRQ_TYPE_COUNT
} irq_type_t;

/*
 * How the interrupt controller decides which core handles an interrupt:
 *   FIXED       — always send to the same core (simple but can overload it)
 *   ROUND_ROBIN — take turns across cores (fair but ignores load)
 *   LOWEST_LOAD — send to the least busy core (smart but more overhead)
 *   AFFINITY    — send to the core that "owns" the device (best for caches)
 */
typedef enum {
    ROUTE_FIXED,
    ROUTE_ROUND_ROBIN,
    ROUTE_LOWEST_LOAD,
    ROUTE_AFFINITY
} route_strategy_t;

/*
 * How VMs are distributed across cores:
 *   PACKED  — cram VMs onto fewest cores (saves power, more contention)
 *   SPREAD  — distribute evenly (less contention, uses more cores)
 *   PINNED  — each VM is locked to a specific core (predictable latency)
 */
typedef enum {
    SCHED_PACKED,
    SCHED_SPREAD,
    SCHED_PINNED
} sched_strategy_t;

/*
 * What kind of work a VM does:
 *   CPU_BOUND — constant computation (like video encoding)
 *   IO_BOUND  — lots of waiting (like a web server)
 *   MIXED     — a bit of both
 */
typedef enum {
    WORKLOAD_CPU_BOUND,
    WORKLOAD_IO_BOUND,
    WORKLOAD_MIXED
} workload_type_t;

/* VM lifecycle states */
typedef enum {
    VM_STOPPED,
    VM_RUNNING,
    VM_WAITING,     /* Waiting for I/O */
    VM_PREEMPTED    /* Kicked off core by scheduler */
} vm_state_t;

/* ── Data Structures ────────────────────────────────────────────── */

/*
 * A single interrupt event.
 * Records when it was created, when it was handled, and by whom.
 */
typedef struct {
    uint32_t        id;
    irq_type_t      type;
    int             target_core;    /* Which core should handle it    */
    int             source_vm;      /* Which VM generated it (-1=hw)  */
    struct timespec created_at;     /* When interrupt was generated    */
    struct timespec handled_at;     /* When a core started handling it */
    double          latency_us;     /* Handling delay in microseconds  */
    bool            handled;
} interrupt_t;

/*
 * A Virtual Machine — a simulated guest OS running on our simulated hardware.
 */
typedef struct {
    int             id;
    char            name[32];
    vm_state_t      state;
    workload_type_t workload;
    int             pinned_core;    /* -1 = not pinned (floats)       */
    int             current_core;   /* Which core is it on right now  */

    /* Performance counters */
    uint64_t        cycles_executed; /* How much work it completed    */
    uint64_t        preemptions;     /* How many times it was paused  */
    uint64_t        interrupts_recv; /* Interrupts delivered to it    */
    double          total_run_us;    /* Total CPU time in microseconds */
    double          total_wait_us;   /* Total time waiting            */
} vm_t;

/*
 * A CPU Core — one worker that can run VMs and handle interrupts.
 */
typedef struct {
    int             id;
    pthread_t       thread;
    bool            running;        /* Is the core thread alive?      */

    /* VMs assigned to this core */
    int             vm_ids[MAX_VMS_PER_CORE];
    int             vm_count;
    int             current_vm_idx; /* Index into vm_ids of running VM */

    /* Interrupt queue — interrupts waiting to be handled */
    interrupt_t     irq_queue[64];
    int             irq_head;
    int             irq_tail;
    pthread_mutex_t irq_lock;

    /* Statistics */
    uint64_t        total_irqs_handled;
    uint64_t        total_cycles;
    double          utilization;    /* 0.0 to 1.0                     */
    double          irq_overhead_us;/* Time spent handling interrupts  */
} cpu_core_t;

/*
 * The Interrupt Controller — like an APIC (Advanced Programmable
 * Interrupt Controller) in real hardware. It receives all interrupts
 * and decides which core should handle each one.
 */
typedef struct {
    route_strategy_t strategy;
    int              rr_next;       /* Next core for round-robin      */
    int              fixed_core;    /* Target core for fixed routing   */

    /* History of all interrupts for analysis */
    interrupt_t      history[MAX_INTERRUPTS];
    int              history_count;
    pthread_mutex_t  lock;

    /* Generation settings */
    double           irqs_per_sec;  /* How fast interrupts arrive     */
    bool             generating;    /* Is the generator running?      */
    pthread_t        gen_thread;    /* Thread that creates interrupts */
} irq_controller_t;

/*
 * The Scheduler — decides which VM runs on which core and for how long.
 */
typedef struct {
    sched_strategy_t strategy;
    int              time_slice_us;
    int              num_cores;
    int              num_vms;
} scheduler_t;

/*
 * Latency statistics — tracks min/max/average/percentiles for
 * interrupt handling latency.
 */
typedef struct {
    double  min_us;
    double  max_us;
    double  avg_us;
    double  p50_us;     /* Median */
    double  p99_us;     /* 99th percentile — the "worst realistic case" */
    int     count;
} latency_stats_t;

/*
 * Per-core statistics snapshot.
 */
typedef struct {
    int     core_id;
    double  utilization;
    int     vm_count;
    int     irqs_handled;
    double  irq_overhead_pct;
    latency_stats_t irq_latency;
} core_stats_t;

/*
 * Overall simulation statistics.
 */
typedef struct {
    int             num_cores;
    int             num_vms;
    core_stats_t    cores[MAX_CORES];
    latency_stats_t overall_latency;
    double          fairness_index;     /* Jain's fairness (0-1, 1=perfect) */
    double          isolation_score;    /* How well VMs are isolated (0-1)  */
    double          total_throughput;   /* Total work done across all VMs   */
} sim_stats_t;

/*
 * Top-level simulation state — holds everything together.
 */
typedef struct {
    cpu_core_t       cores[MAX_CORES];
    int              num_cores;
    vm_t             vms[MAX_VMS];
    int              num_vms;
    irq_controller_t irq_ctrl;
    scheduler_t      scheduler;
    bool             running;
    int              duration_ms;
} simulation_t;

#endif /* SIM_TYPES_H */
