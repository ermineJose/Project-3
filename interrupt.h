/*
 * interrupt.h - Interrupt Controller simulation
 *
 * The interrupt controller is the "traffic cop" of the system.
 * When a device says "I need attention!", the controller decides
 * which CPU core should handle it.
 */

#ifndef INTERRUPT_H
#define INTERRUPT_H

#include "sim_types.h"

/* Initialize the interrupt controller */
void irq_ctrl_init(irq_controller_t *ctrl, route_strategy_t strategy,
                   double irqs_per_sec);

/* Start generating interrupts in a background thread */
void irq_ctrl_start(irq_controller_t *ctrl, simulation_t *sim);

/* Stop generating interrupts */
void irq_ctrl_stop(irq_controller_t *ctrl);

/* Manually inject a single interrupt (for testing) */
void irq_ctrl_inject(irq_controller_t *ctrl, simulation_t *sim,
                     irq_type_t type, int source_vm);

/* Route an interrupt to the appropriate core */
int irq_ctrl_route(irq_controller_t *ctrl, simulation_t *sim,
                   interrupt_t *irq);

/* Get a human-readable name for a routing strategy */
const char *route_strategy_name(route_strategy_t strategy);

/* Get a human-readable name for an interrupt type */
const char *irq_type_name(irq_type_t type);

/* Clean up controller resources */
void irq_ctrl_destroy(irq_controller_t *ctrl);

#endif /* INTERRUPT_H */
