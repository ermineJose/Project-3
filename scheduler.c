/*
 * scheduler.c - Multi-core VM Scheduler implementation
 *
 * BEGINNER GUIDE:
 * Think of this like assigning students to lab tables:
 *
 *   PACKED  — Fill table 1 completely, then table 2, etc.
 *             Pro: Some tables are empty (can power them down).
 *             Con: Crowded tables mean students bump elbows (contention).
 *
 *   SPREAD  — One student per table first, then add more evenly.
 *             Pro: Everyone has space (less contention).
 *             Con: All tables must be active (more power).
 *
 *   PINNED  — Each student has their own assigned seat.
 *             Pro: Predictable, no surprise moves.
 *             Con: Inflexible, some tables may be overloaded.
 */

#include <stdio.h>
#include <string.h>

#include "scheduler.h"
#include "core.h"
#include "vm.h"

void scheduler_init(scheduler_t *sched, sched_strategy_t strategy,
                    int num_cores, int num_vms, int time_slice_us)
{
    sched->strategy = strategy;
    sched->num_cores = num_cores;
    sched->num_vms = num_vms;
    sched->time_slice_us = time_slice_us;
}

void scheduler_assign_vms(scheduler_t *sched, simulation_t *sim)
{
    /* Clear all existing assignments */
    for (int i = 0; i < sim->num_cores; i++) {
        sim->cores[i].vm_count = 0;
        sim->cores[i].current_vm_idx = 0;
    }

    switch (sched->strategy) {
    case SCHED_PACKED:
        /*
         * Pack VMs onto as few cores as possible.
         * Fill each core to MAX_VMS_PER_CORE before moving to the next.
         */
        {
            int core_idx = 0;
            for (int i = 0; i < sim->num_vms; i++) {
                while (core_idx < sim->num_cores &&
                       sim->cores[core_idx].vm_count >= MAX_VMS_PER_CORE) {
                    core_idx++;
                }
                if (core_idx >= sim->num_cores) {
                    fprintf(stderr, "Warning: not enough cores for all VMs "
                            "(packed)\n");
                    break;
                }
                core_assign_vm(&sim->cores[core_idx], sim->vms[i].id);
                sim->vms[i].current_core = core_idx;
                printf("  [PACKED] VM '%s' -> Core %d\n",
                       sim->vms[i].name, core_idx);
            }
        }
        break;

    case SCHED_SPREAD:
        /*
         * Spread VMs evenly across all cores.
         * Round-robin assignment: VM0->Core0, VM1->Core1, VM2->Core0, ...
         */
        for (int i = 0; i < sim->num_vms; i++) {
            int core_idx = i % sim->num_cores;
            core_assign_vm(&sim->cores[core_idx], sim->vms[i].id);
            sim->vms[i].current_core = core_idx;
            printf("  [SPREAD] VM '%s' -> Core %d\n",
                   sim->vms[i].name, core_idx);
        }
        break;

    case SCHED_PINNED:
        /*
         * Each VM has a pre-assigned core (set via vm_pin_to_core).
         * If not pinned, fall back to round-robin.
         */
        {
            int rr = 0;
            for (int i = 0; i < sim->num_vms; i++) {
                int core_idx;
                if (sim->vms[i].pinned_core >= 0 &&
                    sim->vms[i].pinned_core < sim->num_cores) {
                    core_idx = sim->vms[i].pinned_core;
                } else {
                    core_idx = rr % sim->num_cores;
                    rr++;
                }
                core_assign_vm(&sim->cores[core_idx], sim->vms[i].id);
                sim->vms[i].current_core = core_idx;
                printf("  [PINNED] VM '%s' -> Core %d%s\n",
                       sim->vms[i].name, core_idx,
                       sim->vms[i].pinned_core >= 0 ? " (pinned)" : " (auto)");
            }
        }
        break;
    }
}

const char *sched_strategy_name(sched_strategy_t strategy)
{
    switch (strategy) {
    case SCHED_PACKED: return "Packed";
    case SCHED_SPREAD: return "Spread";
    case SCHED_PINNED: return "Pinned";
    default:           return "Unknown";
    }
}
