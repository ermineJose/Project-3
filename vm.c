/*
 * vm.c - Virtual Machine management implementation
 *
 * BEGINNER GUIDE:
 * A Virtual Machine is like a "computer inside a computer."
 * Each VM thinks it has its own CPU, memory, and devices — but really
 * it's sharing the host's hardware with other VMs.
 *
 * The key question: if VM-A is doing heavy work, does VM-B suffer?
 * That's what "performance isolation" is about.
 */

#include <stdio.h>
#include <string.h>

#include "vm.h"

void vm_init(vm_t *vm, int id, const char *name, workload_type_t workload)
{
    memset(vm, 0, sizeof(*vm));
    vm->id = id;
    snprintf(vm->name, sizeof(vm->name), "%s", name);
    vm->state = VM_STOPPED;
    vm->workload = workload;
    vm->pinned_core = -1;   /* Not pinned by default */
    vm->current_core = -1;
}

void vm_pin_to_core(vm_t *vm, int core_id)
{
    vm->pinned_core = core_id;
}

void vm_reset_stats(vm_t *vm)
{
    vm->cycles_executed = 0;
    vm->preemptions = 0;
    vm->interrupts_recv = 0;
    vm->total_run_us = 0;
    vm->total_wait_us = 0;
    vm->state = VM_STOPPED;
    vm->current_core = -1;
}

const char *workload_type_name(workload_type_t type)
{
    switch (type) {
    case WORKLOAD_CPU_BOUND: return "CPU-bound";
    case WORKLOAD_IO_BOUND:  return "IO-bound";
    case WORKLOAD_MIXED:     return "Mixed";
    default:                 return "Unknown";
    }
}

const char *vm_state_name(vm_state_t state)
{
    switch (state) {
    case VM_STOPPED:   return "Stopped";
    case VM_RUNNING:   return "Running";
    case VM_WAITING:   return "Waiting";
    case VM_PREEMPTED: return "Preempted";
    default:           return "Unknown";
    }
}
