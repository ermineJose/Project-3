/*
 * interrupt.c - Interrupt Controller implementation
 *
 * BEGINNER GUIDE:
 * Imagine you're at work, focused on a task. Your phone rings (interrupt!).
 * You stop, answer it, then go back to work. Now imagine:
 *   - You have 4 coworkers (cores) and 1 phone line (interrupts)
 *   - Someone must decide who picks up each call (routing strategy)
 *   - If one person gets ALL the calls, they can't get any work done
 *   - If calls are spread evenly, everyone stays productive
 *
 * That's exactly what this interrupt controller does!
 *
 * Routing strategies:
 *   FIXED       — always ring the same person's phone
 *   ROUND_ROBIN — take turns: core 0, core 1, core 2, core 0, ...
 *   LOWEST_LOAD — ring whoever is least busy
 *   AFFINITY    — ring the person who knows that caller best (cache locality)
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <time.h>

#include "interrupt.h"
#include "core.h"

static uint32_t next_irq_id = 0;

void irq_ctrl_init(irq_controller_t *ctrl, route_strategy_t strategy,
                   double irqs_per_sec)
{
    memset(ctrl, 0, sizeof(*ctrl));
    ctrl->strategy = strategy;
    ctrl->irqs_per_sec = irqs_per_sec;
    ctrl->rr_next = 0;
    ctrl->fixed_core = 0;
    ctrl->generating = false;
    pthread_mutex_init(&ctrl->lock, NULL);
}

/* ── Routing Logic ───────────────────────────────────────────────── */

int irq_ctrl_route(irq_controller_t *ctrl, simulation_t *sim,
                   interrupt_t *irq)
{
    int target = 0;

    switch (ctrl->strategy) {
    case ROUTE_FIXED:
        /* Always send to the same core — simple but creates a bottleneck */
        target = ctrl->fixed_core % sim->num_cores;
        break;

    case ROUTE_ROUND_ROBIN:
        /* Take turns — fair, but doesn't account for load */
        target = ctrl->rr_next % sim->num_cores;
        ctrl->rr_next = (ctrl->rr_next + 1) % sim->num_cores;
        break;

    case ROUTE_LOWEST_LOAD:
        /* Send to the core with the fewest pending interrupts — smart! */
        {
            int min_load = __INT_MAX__;
            for (int i = 0; i < sim->num_cores; i++) {
                int load = sim->cores[i].vm_count * 100 +
                           (int)sim->cores[i].total_irqs_handled;
                if (load < min_load) {
                    min_load = load;
                    target = i;
                }
            }
        }
        break;

    case ROUTE_AFFINITY:
        /*
         * Route to the core where the source VM is running.
         * This is great for cache locality — the core already has
         * relevant data in its cache.
         */
        if (irq->source_vm >= 0 && irq->source_vm < sim->num_vms) {
            int core = sim->vms[irq->source_vm].current_core;
            if (core >= 0 && core < sim->num_cores) {
                target = core;
            } else {
                /* VM not running anywhere, fall back to round-robin */
                target = ctrl->rr_next % sim->num_cores;
                ctrl->rr_next = (ctrl->rr_next + 1) % sim->num_cores;
            }
        } else {
            target = ctrl->rr_next % sim->num_cores;
            ctrl->rr_next = (ctrl->rr_next + 1) % sim->num_cores;
        }
        break;
    }

    irq->target_core = target;
    return target;
}

/* ── Interrupt Injection ─────────────────────────────────────────── */

void irq_ctrl_inject(irq_controller_t *ctrl, simulation_t *sim,
                     irq_type_t type, int source_vm)
{
    interrupt_t irq = {0};
    irq.id = __sync_fetch_and_add(&next_irq_id, 1);
    irq.type = type;
    irq.source_vm = source_vm;
    irq.handled = false;
    clock_gettime(CLOCK_MONOTONIC, &irq.created_at);

    /* Route the interrupt to a core */
    int target = irq_ctrl_route(ctrl, sim, &irq);

    /* Deliver it to that core's queue */
    core_queue_interrupt(&sim->cores[target], &irq);
}

/* ── Interrupt Generator Thread ──────────────────────────────────── */

/*
 * This thread simulates hardware devices generating interrupts
 * at the configured rate. In real hardware, interrupts come from
 * disk controllers, network cards, timers, etc.
 */
static void *irq_generator_func(void *arg)
{
    simulation_t *sim = (simulation_t *)arg;
    irq_controller_t *ctrl = &sim->irq_ctrl;

    /* Calculate delay between interrupts */
    double interval_us = 1e6 / ctrl->irqs_per_sec;
    struct timespec interval = {
        .tv_sec = (long)(interval_us / 1e6),
        .tv_nsec = (long)((long long)(interval_us * 1000) % 1000000000LL)
    };

    while (ctrl->generating) {
        /* Generate a random type of interrupt */
        irq_type_t type = (irq_type_t)(rand() % IRQ_TYPE_COUNT);

        /* Pick a random source VM (or -1 for hardware-only) */
        int source = -1;
        if (sim->num_vms > 0 && (rand() % 3) != 0) {
            source = rand() % sim->num_vms;
        }

        irq_ctrl_inject(ctrl, sim, type, source);

        nanosleep(&interval, NULL);
    }

    return NULL;
}

void irq_ctrl_start(irq_controller_t *ctrl, simulation_t *sim)
{
    ctrl->generating = true;
    pthread_create(&ctrl->gen_thread, NULL, irq_generator_func, sim);
}

void irq_ctrl_stop(irq_controller_t *ctrl)
{
    ctrl->generating = false;
    pthread_join(ctrl->gen_thread, NULL);
}

/* ── String Helpers ──────────────────────────────────────────────── */

const char *route_strategy_name(route_strategy_t strategy)
{
    switch (strategy) {
    case ROUTE_FIXED:       return "Fixed (all to core 0)";
    case ROUTE_ROUND_ROBIN: return "Round-Robin";
    case ROUTE_LOWEST_LOAD: return "Lowest-Load";
    case ROUTE_AFFINITY:    return "Affinity-Based";
    default:                return "Unknown";
    }
}

const char *irq_type_name(irq_type_t type)
{
    switch (type) {
    case IRQ_TIMER:  return "Timer";
    case IRQ_IO:     return "I/O";
    case IRQ_IPI:    return "IPI";
    case IRQ_DEVICE: return "Device";
    default:         return "Unknown";
    }
}

void irq_ctrl_destroy(irq_controller_t *ctrl)
{
    pthread_mutex_destroy(&ctrl->lock);
}
