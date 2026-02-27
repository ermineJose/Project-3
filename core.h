/*
 * core.h - CPU Core simulation
 *
 * Each core runs as its own thread (just like real cores run independently).
 * Cores execute VMs and handle interrupts that are routed to them.
 */

#ifndef CORE_H
#define CORE_H

#include "sim_types.h"

/* Initialize a core (set up locks, zero counters) */
void core_init(cpu_core_t *core, int id);

/* Start the core's thread — it begins executing its assigned VMs */
void core_start(cpu_core_t *core, simulation_t *sim);

/* Stop the core's thread gracefully */
void core_stop(cpu_core_t *core);

/* Assign a VM to this core */
int core_assign_vm(cpu_core_t *core, int vm_id);

/* Remove a VM from this core */
void core_remove_vm(cpu_core_t *core, int vm_id);

/* Queue an interrupt for this core to handle */
void core_queue_interrupt(cpu_core_t *core, interrupt_t *irq);

/* Get current utilization (0.0 - 1.0) */
double core_get_utilization(cpu_core_t *core);

/* Clean up core resources */
void core_destroy(cpu_core_t *core);

#endif /* CORE_H */
