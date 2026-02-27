/*
 * scheduler.h - Multi-core VM Scheduler
 *
 * The scheduler decides which VM goes on which core.
 * This is critical for performance isolation — a bad placement
 * means VMs interfere with each other.
 */

#ifndef SCHEDULER_H
#define SCHEDULER_H

#include "sim_types.h"

/* Initialize the scheduler */
void scheduler_init(scheduler_t *sched, sched_strategy_t strategy,
                    int num_cores, int num_vms, int time_slice_us);

/* Assign all VMs to cores based on the scheduling strategy */
void scheduler_assign_vms(scheduler_t *sched, simulation_t *sim);

/* Get a human-readable name for the scheduling strategy */
const char *sched_strategy_name(sched_strategy_t strategy);

#endif /* SCHEDULER_H */
