/*
 * core.c - CPU Core simulation implementation
 *
 * BEGINNER GUIDE:
 * Think of each core as a worker at a desk. The worker:
 *   1. Picks up a task (VM) and works on it for a time slice
 *   2. Gets interrupted by phone calls (interrupts) — must handle them
 *   3. Switches to the next task (VM) when the time slice expires
 *   4. Repeats until told to stop
 *
 * The more VMs on one core = more context switching = more overhead.
 * The more interrupts on one core = more "phone calls" = less real work done.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sched.h>
#include <errno.h>

#include "core.h"

/* ── Helper: get current time in microseconds ────────────────────── */

static double timespec_to_us(struct timespec *ts)
{
    return ts->tv_sec * 1e6 + ts->tv_nsec / 1000.0;
}

static double time_diff_us(struct timespec *start, struct timespec *end)
{
    return timespec_to_us(end) - timespec_to_us(start);
}

/* ── Core Initialization ─────────────────────────────────────────── */

void core_init(cpu_core_t *core, int id)
{
    memset(core, 0, sizeof(*core));
    core->id = id;
    core->running = false;
    core->vm_count = 0;
    core->current_vm_idx = 0;
    core->irq_head = 0;
    core->irq_tail = 0;
    pthread_mutex_init(&core->irq_lock, NULL);
}

/* ── VM Assignment ───────────────────────────────────────────────── */

int core_assign_vm(cpu_core_t *core, int vm_id)
{
    if (core->vm_count >= MAX_VMS_PER_CORE) {
        return -1;  /* Core is full */
    }
    core->vm_ids[core->vm_count] = vm_id;
    core->vm_count++;
    return 0;
}

void core_remove_vm(cpu_core_t *core, int vm_id)
{
    for (int i = 0; i < core->vm_count; i++) {
        if (core->vm_ids[i] == vm_id) {
            /* Shift remaining VMs down */
            for (int j = i; j < core->vm_count - 1; j++) {
                core->vm_ids[j] = core->vm_ids[j + 1];
            }
            core->vm_count--;
            if (core->current_vm_idx >= core->vm_count && core->vm_count > 0) {
                core->current_vm_idx = 0;
            }
            return;
        }
    }
}

/* ── Interrupt Queue ─────────────────────────────────────────────── */

void core_queue_interrupt(cpu_core_t *core, interrupt_t *irq)
{
    pthread_mutex_lock(&core->irq_lock);

    int next_tail = (core->irq_tail + 1) % 64;
    if (next_tail != core->irq_head) {
        core->irq_queue[core->irq_tail] = *irq;
        core->irq_tail = next_tail;
    }
    /* If queue is full, interrupt is dropped (like real hardware under load) */

    pthread_mutex_unlock(&core->irq_lock);
}

/*
 * Process all pending interrupts on this core.
 * Returns the total time spent handling them (in microseconds).
 */
static double core_process_interrupts(cpu_core_t *core, simulation_t *sim)
{
    double total_overhead = 0.0;

    pthread_mutex_lock(&core->irq_lock);

    while (core->irq_head != core->irq_tail) {
        interrupt_t *irq = &core->irq_queue[core->irq_head];
        core->irq_head = (core->irq_head + 1) % 64;

        /* Record when we started handling this interrupt */
        struct timespec now;
        clock_gettime(CLOCK_MONOTONIC, &now);
        irq->handled_at = now;
        irq->latency_us = time_diff_us(&irq->created_at, &now);
        irq->handled = true;

        /*
         * Simulate interrupt handling cost:
         *   TIMER  — cheap (1-5 us)
         *   IO     — moderate (5-20 us)
         *   IPI    — cheap (1-3 us)
         *   DEVICE — expensive (10-50 us)
         */
        double cost_us;
        switch (irq->type) {
        case IRQ_TIMER:  cost_us = 2.0 + (rand() % 3);   break;
        case IRQ_IO:     cost_us = 8.0 + (rand() % 12);   break;
        case IRQ_IPI:    cost_us = 1.0 + (rand() % 2);    break;
        case IRQ_DEVICE: cost_us = 15.0 + (rand() % 35);  break;
        default:         cost_us = 5.0;                    break;
        }

        /* Simulate the handling time by busy-waiting */
        struct timespec delay = {
            .tv_sec = 0,
            .tv_nsec = (long)(cost_us * 1000)
        };
        nanosleep(&delay, NULL);

        total_overhead += cost_us;
        core->total_irqs_handled++;

        /* If the interrupt targets a specific VM, count it */
        if (irq->source_vm >= 0 && irq->source_vm < sim->num_vms) {
            sim->vms[irq->source_vm].interrupts_recv++;
        }

        /* Update history in the interrupt controller */
        pthread_mutex_lock(&sim->irq_ctrl.lock);
        if (sim->irq_ctrl.history_count < MAX_INTERRUPTS) {
            sim->irq_ctrl.history[sim->irq_ctrl.history_count] = *irq;
            sim->irq_ctrl.history_count++;
        }
        pthread_mutex_unlock(&sim->irq_ctrl.lock);
    }

    pthread_mutex_unlock(&core->irq_lock);
    return total_overhead;
}

/*
 * Simulate running the current VM for one time slice.
 *
 * CPU_BOUND VMs use the entire slice (lots of work done).
 * IO_BOUND VMs only use part of the slice then "wait" (less CPU, more idle).
 * MIXED VMs are somewhere in between.
 */
static void core_run_vm_slice(cpu_core_t *core, simulation_t *sim, int slice_us)
{
    if (core->vm_count == 0) return;

    int vm_id = core->vm_ids[core->current_vm_idx];
    vm_t *vm = &sim->vms[vm_id];
    vm->state = VM_RUNNING;
    vm->current_core = core->id;

    /* Determine how much of the time slice this VM actually uses */
    double active_fraction;
    switch (vm->workload) {
    case WORKLOAD_CPU_BOUND: active_fraction = 0.95; break;
    case WORKLOAD_IO_BOUND:  active_fraction = 0.30; break;
    case WORKLOAD_MIXED:     active_fraction = 0.60; break;
    default:                 active_fraction = 0.50; break;
    }

    int active_us = (int)(slice_us * active_fraction);
    int idle_us   = slice_us - active_us;

    /* Simulate active computation */
    struct timespec work_time = {
        .tv_sec = 0,
        .tv_nsec = (long)active_us * 1000
    };
    nanosleep(&work_time, NULL);

    vm->cycles_executed += active_us;  /* 1 cycle per microsecond (simplified) */
    vm->total_run_us += active_us;

    /* Simulate idle/waiting time for IO-bound VMs */
    if (idle_us > 0) {
        vm->state = VM_WAITING;
        struct timespec wait_time = {
            .tv_sec = 0,
            .tv_nsec = (long)idle_us * 1000
        };
        nanosleep(&wait_time, NULL);
        vm->total_wait_us += idle_us;
    }

    /* Move to next VM (round-robin within this core) */
    vm->state = VM_PREEMPTED;
    vm->preemptions++;
    core->current_vm_idx = (core->current_vm_idx + 1) % core->vm_count;
    core->total_cycles += slice_us;
}

/* ── Core Thread Function ────────────────────────────────────────── */

/*
 * This is the main loop for each core. It runs in its own thread.
 * Real CPUs do something similar: run a task, check for interrupts, repeat.
 */
static void *core_thread_func(void *arg)
{
    /* arg points to a struct with core + sim pointers */
    struct { cpu_core_t *core; simulation_t *sim; } *ctx = arg;
    cpu_core_t *core = ctx->core;
    simulation_t *sim = ctx->sim;
    free(ctx);

    /* Try to pin this thread to a real CPU core (best-effort) */
    cpu_set_t cpuset;
    CPU_ZERO(&cpuset);
    CPU_SET(core->id % sysconf(_SC_NPROCESSORS_ONLN), &cpuset);
    pthread_setaffinity_np(pthread_self(), sizeof(cpuset), &cpuset);

    struct timespec start_time;
    clock_gettime(CLOCK_MONOTONIC, &start_time);

    while (core->running) {
        /* Step 1: Handle any pending interrupts */
        double irq_cost = core_process_interrupts(core, sim);
        core->irq_overhead_us += irq_cost;

        /* Step 2: Run the current VM for a time slice */
        int effective_slice = sim->scheduler.time_slice_us - (int)irq_cost;
        if (effective_slice < 100) effective_slice = 100;

        if (core->vm_count > 0) {
            core_run_vm_slice(core, sim, effective_slice);
        } else {
            /* Core is idle — no VMs assigned */
            struct timespec idle = { .tv_sec = 0, .tv_nsec = 500000 };
            nanosleep(&idle, NULL);
        }
    }

    /* Calculate utilization */
    struct timespec end_time;
    clock_gettime(CLOCK_MONOTONIC, &end_time);
    double total_time_us = time_diff_us(&start_time, &end_time);

    if (total_time_us > 0) {
        double busy_time = total_time_us - (core->vm_count == 0 ? total_time_us : 0);
        core->utilization = busy_time / total_time_us;
        if (core->vm_count == 0) core->utilization = 0.0;
    }

    return NULL;
}

/* ── Start / Stop ────────────────────────────────────────────────── */

void core_start(cpu_core_t *core, simulation_t *sim)
{
    core->running = true;

    /* Allocate context to pass both core and sim to the thread */
    struct { cpu_core_t *core; simulation_t *sim; } *ctx = malloc(sizeof(*ctx));
    ctx->core = core;
    ctx->sim = sim;

    pthread_create(&core->thread, NULL, core_thread_func, ctx);
}

void core_stop(cpu_core_t *core)
{
    core->running = false;
    pthread_join(core->thread, NULL);
}

double core_get_utilization(cpu_core_t *core)
{
    return core->utilization;
}

void core_destroy(cpu_core_t *core)
{
    pthread_mutex_destroy(&core->irq_lock);
}
