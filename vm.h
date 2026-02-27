/*
 * vm.h - Virtual Machine management
 *
 * VMs are the "guests" that run on our simulated CPU cores.
 * Each VM has a workload type that determines how it uses the CPU.
 */

#ifndef VM_H
#define VM_H

#include "sim_types.h"

/* Create and initialize a VM */
void vm_init(vm_t *vm, int id, const char *name, workload_type_t workload);

/* Pin a VM to a specific core (-1 = unpinned, floats freely) */
void vm_pin_to_core(vm_t *vm, int core_id);

/* Reset VM statistics (for running multiple scenarios) */
void vm_reset_stats(vm_t *vm);

/* Get a human-readable name for a workload type */
const char *workload_type_name(workload_type_t type);

/* Get a human-readable name for a VM state */
const char *vm_state_name(vm_state_t state);

#endif /* VM_H */
