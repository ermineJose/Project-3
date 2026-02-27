/*
 * stats.h - Statistics collection and reporting
 *
 * Collects latency measurements, utilization data, and fairness metrics.
 * This is how we measure whether our isolation strategies actually work.
 */

#ifndef STATS_H
#define STATS_H

#include "sim_types.h"

/* Compute all statistics from the current simulation state */
void stats_compute(simulation_t *sim, sim_stats_t *stats);

/* Print a formatted report of the simulation results */
void stats_print_report(sim_stats_t *stats, const char *scenario_name,
                        const char *sched_name, const char *route_name);

/* Print a comparison table of multiple scenario results */
void stats_print_comparison(sim_stats_t results[], const char *names[],
                            int count);

/* Print per-VM performance breakdown */
void stats_print_vm_report(simulation_t *sim);

#endif /* STATS_H */
