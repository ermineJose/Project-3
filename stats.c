/*
 * stats.c - Statistics collection and reporting
 *
 * BEGINNER GUIDE:
 * After the simulation runs, we need to answer:
 *   1. How fast were interrupts handled? (latency)
 *   2. Were all cores equally busy? (utilization balance)
 *   3. Did all VMs get fair CPU time? (Jain's Fairness Index)
 *   4. Did noisy VMs hurt quiet ones? (isolation score)
 *
 * Key metrics:
 *   - p99 latency: The worst 1% of cases. If p99 = 100us, then 99% of
 *     interrupts were handled in <100us. This matters more than average!
 *   - Jain's Fairness: A number from 0 to 1. If 1.0, all VMs got equal
 *     CPU time. If 0.5, it's very unfair.
 *   - Isolation Score: How much a noisy VM affects its neighbors.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#include "stats.h"
#include "vm.h"

/* ── Helper: compare doubles for qsort ──────────────────────────── */

static int cmp_double(const void *a, const void *b)
{
    double da = *(const double *)a;
    double db = *(const double *)b;
    if (da < db) return -1;
    if (da > db) return 1;
    return 0;
}

/* ── Compute latency statistics from interrupt history ───────────── */

static void compute_latency(irq_controller_t *ctrl, latency_stats_t *lat)
{
    memset(lat, 0, sizeof(*lat));
    lat->min_us = 1e9;

    if (ctrl->history_count == 0) {
        lat->min_us = 0;
        return;
    }

    /* Collect all latency values */
    double *values = malloc(ctrl->history_count * sizeof(double));
    int valid = 0;

    for (int i = 0; i < ctrl->history_count; i++) {
        if (ctrl->history[i].handled) {
            values[valid] = ctrl->history[i].latency_us;
            valid++;
        }
    }

    if (valid == 0) {
        free(values);
        lat->min_us = 0;
        return;
    }

    /* Sort for percentile calculation */
    qsort(values, valid, sizeof(double), cmp_double);

    /* Compute statistics */
    double sum = 0;
    lat->min_us = values[0];
    lat->max_us = values[valid - 1];
    for (int i = 0; i < valid; i++) {
        sum += values[i];
    }
    lat->avg_us = sum / valid;
    lat->p50_us = values[valid / 2];
    lat->p99_us = values[(int)(valid * 0.99)];
    lat->count = valid;

    free(values);
}

/* ── Compute Jain's Fairness Index ──────────────────────────────── */

/*
 * Jain's Fairness Index = (sum(xi))^2 / (n * sum(xi^2))
 * Range: 1/n (worst) to 1.0 (perfect fairness)
 * If all VMs get equal throughput, fairness = 1.0
 */
static double compute_fairness(simulation_t *sim)
{
    if (sim->num_vms <= 1) return 1.0;

    double sum = 0, sum_sq = 0;
    int count = 0;

    for (int i = 0; i < sim->num_vms; i++) {
        double throughput = (double)sim->vms[i].cycles_executed;
        if (throughput > 0) {
            sum += throughput;
            sum_sq += throughput * throughput;
            count++;
        }
    }

    if (count == 0 || sum_sq == 0) return 0.0;
    return (sum * sum) / (count * sum_sq);
}

/*
 * Isolation score: how much does the busiest VM affect the quietest?
 * Computed as the ratio of min throughput to max throughput (normalized
 * by workload expectations).
 * Score of 1.0 = perfect isolation, 0.0 = terrible isolation.
 */
static double compute_isolation(simulation_t *sim)
{
    if (sim->num_vms <= 1) return 1.0;

    double max_throughput = 0;
    double min_throughput = 1e18;

    for (int i = 0; i < sim->num_vms; i++) {
        /* Normalize by expected workload factor */
        double factor;
        switch (sim->vms[i].workload) {
        case WORKLOAD_CPU_BOUND: factor = 1.0;  break;
        case WORKLOAD_IO_BOUND:  factor = 3.0;  break;
        case WORKLOAD_MIXED:     factor = 1.6;  break;
        default:                 factor = 1.0;  break;
        }
        double normalized = sim->vms[i].cycles_executed * factor;
        if (normalized > max_throughput) max_throughput = normalized;
        if (normalized < min_throughput) min_throughput = normalized;
    }

    if (max_throughput == 0) return 0.0;
    return min_throughput / max_throughput;
}

/* ── Main Statistics Computation ─────────────────────────────────── */

void stats_compute(simulation_t *sim, sim_stats_t *stats)
{
    memset(stats, 0, sizeof(*stats));
    stats->num_cores = sim->num_cores;
    stats->num_vms = sim->num_vms;

    /* Per-core statistics */
    for (int i = 0; i < sim->num_cores; i++) {
        cpu_core_t *c = &sim->cores[i];
        core_stats_t *cs = &stats->cores[i];

        cs->core_id = i;
        cs->vm_count = c->vm_count;
        cs->irqs_handled = (int)c->total_irqs_handled;
        cs->utilization = c->vm_count > 0 ? 1.0 : 0.0;

        /* IRQ overhead as percentage of total time */
        double total_us = (double)c->total_cycles;
        if (total_us > 0) {
            cs->irq_overhead_pct = (c->irq_overhead_us / total_us) * 100.0;
        }
    }

    /* Overall interrupt latency */
    compute_latency(&sim->irq_ctrl, &stats->overall_latency);

    /* Fairness and isolation */
    stats->fairness_index = compute_fairness(sim);
    stats->isolation_score = compute_isolation(sim);

    /* Total throughput */
    for (int i = 0; i < sim->num_vms; i++) {
        stats->total_throughput += sim->vms[i].cycles_executed;
    }
}

/* ── Reporting ───────────────────────────────────────────────────── */

void stats_print_report(sim_stats_t *stats, const char *scenario_name,
                        const char *sched_name, const char *route_name)
{
    printf("\n");
    printf("================================================================\n");
    printf("  SCENARIO: %s\n", scenario_name);
    printf("  Scheduler: %s | IRQ Routing: %s\n", sched_name, route_name);
    printf("================================================================\n");

    /* Core utilization */
    printf("\n  Core  | VMs | IRQs Handled | IRQ Overhead\n");
    printf("  ------+-----+--------------+-------------\n");
    for (int i = 0; i < stats->num_cores; i++) {
        core_stats_t *cs = &stats->cores[i];
        printf("  %4d  | %3d | %12d | %8.1f%%\n",
               cs->core_id, cs->vm_count, cs->irqs_handled,
               cs->irq_overhead_pct);
    }

    /* Interrupt latency */
    printf("\n  Interrupt Latency (microseconds):\n");
    printf("    Samples: %d\n", stats->overall_latency.count);
    if (stats->overall_latency.count > 0) {
        printf("    Min:     %.1f us\n", stats->overall_latency.min_us);
        printf("    Avg:     %.1f us\n", stats->overall_latency.avg_us);
        printf("    p50:     %.1f us\n", stats->overall_latency.p50_us);
        printf("    p99:     %.1f us\n", stats->overall_latency.p99_us);
        printf("    Max:     %.1f us\n", stats->overall_latency.max_us);
    }

    /* Quality metrics */
    printf("\n  Quality Metrics:\n");
    printf("    Total Throughput:   %.0f cycles\n", stats->total_throughput);
    printf("    Fairness Index:     %.3f  (1.0 = perfect)\n",
           stats->fairness_index);
    printf("    Isolation Score:    %.3f  (1.0 = perfect)\n",
           stats->isolation_score);
    printf("================================================================\n");
}

void stats_print_vm_report(simulation_t *sim)
{
    printf("\n  Per-VM Performance:\n");
    printf("  %-12s | %-10s | Core | %12s | %10s | %8s\n",
           "VM", "Workload", "Cycles", "Preemptions", "IRQs");
    printf("  -------------+------------+------+--------------+"
           "------------+---------\n");

    for (int i = 0; i < sim->num_vms; i++) {
        vm_t *v = &sim->vms[i];
        printf("  %-12s | %-10s | %4d | %12lu | %10lu | %8lu\n",
               v->name, workload_type_name(v->workload),
               v->current_core,
               (unsigned long)v->cycles_executed,
               (unsigned long)v->preemptions,
               (unsigned long)v->interrupts_recv);
    }
}

void stats_print_comparison(sim_stats_t results[], const char *names[],
                            int count)
{
    printf("\n\n");
    printf("================================================================"
           "================\n");
    printf("                    SCENARIO COMPARISON SUMMARY\n");
    printf("================================================================"
           "================\n");

    printf("\n  %-28s | %10s | %8s | %9s | %8s\n",
           "Scenario", "Throughput", "Fairness", "Isolation", "p99 Lat");
    printf("  -----------------------------+------------+----------+"
           "-----------+---------\n");

    for (int i = 0; i < count; i++) {
        printf("  %-28s | %10.0f | %8.3f | %9.3f | %6.1fus\n",
               names[i],
               results[i].total_throughput,
               results[i].fairness_index,
               results[i].isolation_score,
               results[i].overall_latency.p99_us);
    }

    /* Find best in each category */
    printf("\n  Best Results:\n");

    int best_tp = 0, best_fair = 0, best_iso = 0, best_lat = 0;
    for (int i = 1; i < count; i++) {
        if (results[i].total_throughput > results[best_tp].total_throughput)
            best_tp = i;
        if (results[i].fairness_index > results[best_fair].fairness_index)
            best_fair = i;
        if (results[i].isolation_score > results[best_iso].isolation_score)
            best_iso = i;
        if (results[i].overall_latency.count > 0 &&
            (results[best_lat].overall_latency.count == 0 ||
             results[i].overall_latency.p99_us <
             results[best_lat].overall_latency.p99_us))
            best_lat = i;
    }

    printf("    Highest Throughput:   %s\n", names[best_tp]);
    printf("    Best Fairness:        %s\n", names[best_fair]);
    printf("    Best Isolation:       %s\n", names[best_iso]);
    printf("    Lowest p99 Latency:   %s\n", names[best_lat]);

    printf("================================================================"
           "================\n\n");
}
