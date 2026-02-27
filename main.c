/*
 * main.c - Interrupt & CPU Isolation Simulator
 *
 * ======================================================================
 *  PROJECT 3: Interrupt & CPU Isolation Simulator
 *
 *  This simulator demonstrates how multi-core scheduling, interrupt
 *  routing, and VM placement affect performance isolation.
 *
 *  We run 5 scenarios and compare the results:
 *
 *  1) BASELINE        — VMs spread across cores, round-robin interrupts
 *  2) PINNED          — Each VM pinned to a dedicated core
 *  3) IRQ FLOOD       — All interrupts routed to one core (bottleneck!)
 *  4) NOISY NEIGHBOR  — CPU-hungry VMs packed with quiet ones
 *  5) OPTIMAL         — Pinned VMs + affinity-based interrupt routing
 *
 *  After all scenarios run, a comparison table shows which strategy
 *  wins on throughput, fairness, isolation, and latency.
 * ======================================================================
 *
 *  BEGINNER READING ORDER:
 *    1. sim_types.h  — Data structures (the "nouns")
 *    2. vm.c         — VM management (simplest)
 *    3. core.c       — Core simulation (the "workers")
 *    4. interrupt.c  — Interrupt controller (the "traffic cop")
 *    5. scheduler.c  — VM-to-core assignment (the "planner")
 *    6. stats.c      — Measurement & reporting
 *    7. main.c       — This file (puts it all together)
 * ======================================================================
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <time.h>

#include "sim_types.h"
#include "core.h"
#include "vm.h"
#include "interrupt.h"
#include "scheduler.h"
#include "stats.h"

#define NUM_SCENARIOS 5

/* ── Simulation Lifecycle ────────────────────────────────────────── */

/*
 * Initialize a fresh simulation with the given parameters.
 */
static void sim_init(simulation_t *sim, int num_cores, int num_vms,
                     sched_strategy_t sched_strat,
                     route_strategy_t route_strat,
                     double irqs_per_sec, int duration_ms)
{
    memset(sim, 0, sizeof(*sim));
    sim->num_cores = num_cores;
    sim->num_vms = num_vms;
    sim->duration_ms = duration_ms;
    sim->running = false;

    /* Initialize cores */
    for (int i = 0; i < num_cores; i++) {
        core_init(&sim->cores[i], i);
    }

    /* Initialize interrupt controller */
    irq_ctrl_init(&sim->irq_ctrl, route_strat, irqs_per_sec);

    /* Initialize scheduler */
    scheduler_init(&sim->scheduler, sched_strat, num_cores, num_vms,
                   TIME_SLICE_US);
}

/*
 * Run the simulation for the configured duration.
 */
static void sim_run(simulation_t *sim)
{
    sim->running = true;

    /* Start all cores */
    for (int i = 0; i < sim->num_cores; i++) {
        core_start(&sim->cores[i], sim);
    }

    /* Start interrupt generation */
    irq_ctrl_start(&sim->irq_ctrl, sim);

    /* Let the simulation run */
    struct timespec duration = {
        .tv_sec = sim->duration_ms / 1000,
        .tv_nsec = (sim->duration_ms % 1000) * 1000000L
    };
    nanosleep(&duration, NULL);

    /* Stop everything */
    irq_ctrl_stop(&sim->irq_ctrl);
    sim->running = false;

    for (int i = 0; i < sim->num_cores; i++) {
        core_stop(&sim->cores[i]);
    }
}

/*
 * Clean up simulation resources.
 */
static void sim_destroy(simulation_t *sim)
{
    for (int i = 0; i < sim->num_cores; i++) {
        core_destroy(&sim->cores[i]);
    }
    irq_ctrl_destroy(&sim->irq_ctrl);
}

/* ── Scenario Definitions ────────────────────────────────────────── */

/*
 * Create the standard set of VMs used across scenarios.
 * Mix of workload types to see how they interact.
 */
static void create_standard_vms(simulation_t *sim)
{
    vm_init(&sim->vms[0], 0, "web-server",  WORKLOAD_IO_BOUND);
    vm_init(&sim->vms[1], 1, "database",    WORKLOAD_MIXED);
    vm_init(&sim->vms[2], 2, "batch-job",   WORKLOAD_CPU_BOUND);
    vm_init(&sim->vms[3], 3, "api-gateway", WORKLOAD_IO_BOUND);
}

/*
 * Scenario 1: BASELINE
 * VMs spread across cores, round-robin interrupt routing.
 * This is the "default" — not optimized, but not terrible.
 */
static void run_scenario_baseline(sim_stats_t *result)
{
    printf("\n>>> Scenario 1: BASELINE (Spread + Round-Robin IRQs)\n");
    printf("    What: VMs distributed evenly, interrupts take turns.\n");
    printf("    Expect: Decent fairness, moderate latency.\n\n");

    simulation_t sim;
    sim_init(&sim, 4, 4, SCHED_SPREAD, ROUTE_ROUND_ROBIN,
             5000.0, SIM_DURATION_MS);
    create_standard_vms(&sim);
    scheduler_assign_vms(&sim.scheduler, &sim);

    sim_run(&sim);

    stats_compute(&sim, result);
    stats_print_report(result, "Baseline",
                       sched_strategy_name(sim.scheduler.strategy),
                       route_strategy_name(sim.irq_ctrl.strategy));
    stats_print_vm_report(&sim);
    sim_destroy(&sim);
}

/*
 * Scenario 2: PINNED VMs
 * Each VM gets its own dedicated core.
 * Best for isolation — no VM can steal another's CPU time.
 */
static void run_scenario_pinned(sim_stats_t *result)
{
    printf("\n>>> Scenario 2: PINNED VMs (Each VM on its own core)\n");
    printf("    What: Each VM locked to a dedicated core.\n");
    printf("    Expect: Best isolation, predictable performance.\n\n");

    simulation_t sim;
    sim_init(&sim, 4, 4, SCHED_PINNED, ROUTE_AFFINITY,
             5000.0, SIM_DURATION_MS);
    create_standard_vms(&sim);

    /* Pin each VM to its own core */
    for (int i = 0; i < 4; i++) {
        vm_pin_to_core(&sim.vms[i], i);
    }
    scheduler_assign_vms(&sim.scheduler, &sim);

    sim_run(&sim);

    stats_compute(&sim, result);
    stats_print_report(result, "Pinned VMs",
                       sched_strategy_name(sim.scheduler.strategy),
                       route_strategy_name(sim.irq_ctrl.strategy));
    stats_print_vm_report(&sim);
    sim_destroy(&sim);
}

/*
 * Scenario 3: INTERRUPT FLOOD
 * All interrupts routed to core 0 — simulates a misconfigured system.
 * Core 0 spends all its time handling interrupts, starving its VMs.
 */
static void run_scenario_irq_flood(sim_stats_t *result)
{
    printf("\n>>> Scenario 3: IRQ FLOOD (All interrupts to core 0)\n");
    printf("    What: Every interrupt goes to one core. Rate: 20K/sec.\n");
    printf("    Expect: Core 0 overwhelmed, high latency, poor isolation.\n\n");

    simulation_t sim;
    sim_init(&sim, 4, 4, SCHED_SPREAD, ROUTE_FIXED,
             20000.0, SIM_DURATION_MS);     /* 20K IRQs/sec! */
    sim.irq_ctrl.fixed_core = 0;
    create_standard_vms(&sim);
    scheduler_assign_vms(&sim.scheduler, &sim);

    sim_run(&sim);

    stats_compute(&sim, result);
    stats_print_report(result, "IRQ Flood (Core 0)",
                       sched_strategy_name(sim.scheduler.strategy),
                       route_strategy_name(sim.irq_ctrl.strategy));
    stats_print_vm_report(&sim);
    sim_destroy(&sim);
}

/*
 * Scenario 4: NOISY NEIGHBOR
 * Two CPU-bound VMs packed onto the same core as an IO-bound VM.
 * The IO-bound VM ("web-server") should suffer.
 */
static void run_scenario_noisy_neighbor(sim_stats_t *result)
{
    printf("\n>>> Scenario 4: NOISY NEIGHBOR (Packed scheduling)\n");
    printf("    What: CPU-heavy VMs share cores with latency-sensitive VMs.\n");
    printf("    Expect: IO-bound VMs starved, poor fairness.\n\n");

    simulation_t sim;
    sim_init(&sim, 2, 4, SCHED_PACKED, ROUTE_ROUND_ROBIN,
             5000.0, SIM_DURATION_MS);

    /* 4 VMs on only 2 cores — crowded! */
    vm_init(&sim.vms[0], 0, "web-server",  WORKLOAD_IO_BOUND);
    vm_init(&sim.vms[1], 1, "heavy-calc1", WORKLOAD_CPU_BOUND);
    vm_init(&sim.vms[2], 2, "heavy-calc2", WORKLOAD_CPU_BOUND);
    vm_init(&sim.vms[3], 3, "api-gw",      WORKLOAD_IO_BOUND);

    scheduler_assign_vms(&sim.scheduler, &sim);

    sim_run(&sim);

    stats_compute(&sim, result);
    stats_print_report(result, "Noisy Neighbor",
                       sched_strategy_name(sim.scheduler.strategy),
                       route_strategy_name(sim.irq_ctrl.strategy));
    stats_print_vm_report(&sim);
    sim_destroy(&sim);
}

/*
 * Scenario 5: OPTIMAL ISOLATION
 * Pinned VMs + affinity-based interrupts + dedicated core for system IRQs.
 * This represents "best practice" in real cloud environments.
 */
static void run_scenario_optimal(sim_stats_t *result)
{
    printf("\n>>> Scenario 5: OPTIMAL ISOLATION (Pinned + Affinity IRQs)\n");
    printf("    What: VMs pinned, IRQs follow affinity, dedicated IRQ core.\n");
    printf("    Expect: Best overall balance of throughput and isolation.\n\n");

    simulation_t sim;
    sim_init(&sim, 4, 4, SCHED_PINNED, ROUTE_AFFINITY,
             5000.0, SIM_DURATION_MS);
    create_standard_vms(&sim);

    /* Pin VMs strategically:
     * Core 0: web-server (IO-bound — needs fast interrupt response)
     * Core 1: database (mixed)
     * Core 2: batch-job (CPU-bound — doesn't care about latency)
     * Core 3: api-gateway (IO-bound)
     */
    vm_pin_to_core(&sim.vms[0], 0);
    vm_pin_to_core(&sim.vms[1], 1);
    vm_pin_to_core(&sim.vms[2], 2);
    vm_pin_to_core(&sim.vms[3], 3);

    scheduler_assign_vms(&sim.scheduler, &sim);

    sim_run(&sim);

    stats_compute(&sim, result);
    stats_print_report(result, "Optimal Isolation",
                       sched_strategy_name(sim.scheduler.strategy),
                       route_strategy_name(sim.irq_ctrl.strategy));
    stats_print_vm_report(&sim);
    sim_destroy(&sim);
}

/* ── Main ────────────────────────────────────────────────────────── */

int main(void)
{
    srand((unsigned)time(NULL));

    printf("================================================================\n");
    printf("   INTERRUPT & CPU ISOLATION SIMULATOR\n");
    printf("   Project 3: Multi-core Scheduling & Interrupt Routing\n");
    printf("================================================================\n");
    printf("\n");
    printf("This simulator demonstrates how CPU pinning, interrupt routing,\n");
    printf("and scheduling strategies affect VM performance isolation.\n");
    printf("\n");
    printf("Running %d scenarios, each for %d ms...\n",
           NUM_SCENARIOS, SIM_DURATION_MS);

    sim_stats_t results[NUM_SCENARIOS];
    const char *names[NUM_SCENARIOS] = {
        "1. Baseline (Spread+RR)",
        "2. Pinned VMs",
        "3. IRQ Flood (All->Core0)",
        "4. Noisy Neighbor (Packed)",
        "5. Optimal (Pinned+Affinity)"
    };

    /* Run all scenarios */
    run_scenario_baseline(&results[0]);
    run_scenario_pinned(&results[1]);
    run_scenario_irq_flood(&results[2]);
    run_scenario_noisy_neighbor(&results[3]);
    run_scenario_optimal(&results[4]);

    /* Print comparison */
    stats_print_comparison(results, names, NUM_SCENARIOS);

    /* Print educational summary */
    printf("================================================================\n");
    printf("  WHAT DID WE LEARN?\n");
    printf("================================================================\n");
    printf("\n");
    printf("  1. CPU PINNING matters:\n");
    printf("     Pinning VMs to dedicated cores prevents them from\n");
    printf("     interfering with each other. Without pinning, the OS\n");
    printf("     scheduler can move VMs around, causing cache thrashing.\n");
    printf("\n");
    printf("  2. INTERRUPT ROUTING matters:\n");
    printf("     Sending all interrupts to one core (IRQ Flood) is\n");
    printf("     disastrous — that core can't do real work. Spreading\n");
    printf("     interrupts (round-robin) helps, but affinity-based\n");
    printf("     routing is best (keeps data in cache).\n");
    printf("\n");
    printf("  3. NOISY NEIGHBORS are real:\n");
    printf("     A CPU-hungry VM sharing a core with a latency-sensitive\n");
    printf("     VM will hurt the sensitive VM's response times.\n");
    printf("     This is why cloud providers use CPU isolation.\n");
    printf("\n");
    printf("  4. OPTIMAL = Pinning + Affinity:\n");
    printf("     The best strategy combines dedicated cores per VM\n");
    printf("     with affinity-based interrupt routing. This gives:\n");
    printf("     - Predictable latency (each VM has its own core)\n");
    printf("     - Good cache behavior (interrupts stay local)\n");
    printf("     - Fair resource distribution\n");
    printf("\n");
    printf("  Real-world examples:\n");
    printf("     - AWS: 'CPU credits' and 'dedicated instances'\n");
    printf("     - Linux: isolcpus, irqbalance, taskset, cgroups\n");
    printf("     - KVM/QEMU: vcpu pinning via libvirt XML\n");
    printf("================================================================\n");

    return 0;
}
