// Group 4 Project 2

// Test cases @Zheqi

#include "thread_manager.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <limits.h>


static void print_usage(const char *prog) {
    printf("Usage:\n");
    printf("  %s\n", prog);
    printf("      Run one random test using default values.\n\n");
    printf("  %s suite [<unit_usec>] [<show_diagram>]\n", prog);
    printf("      Run fixed corner-case tests plus one random test.\n\n");
    printf("  %s <total_customers> <total_stair_steps> <seed>\n", prog);
    printf("      <max_batch_size> <max_consecutive_batches> <unit_usec> [<show_diagram>]\n");
    printf("      Run one random test using your config.\n");
}


static int parse_int(const char *s) {
    char *end = NULL;
    const long v = strtol(s, &end, 10);
    if (!s || !s[0] || (end && *end != '\0')) return -1;
    if (v < INT_MIN || v > INT_MAX) return -1;
    return (int) v;
}


static int is_valid_config(const StairConfig *cfg) {
    if (cfg->total_customers <= 0 || cfg->total_customers > 30) return 0;
    if (cfg->total_stair_steps <= 0 || cfg->total_stair_steps > 13) return 0;
    if (cfg->max_batch_size <= 0) return 0;
    if (cfg->max_consecutive_batches <= 0) return 0;
    if (cfg->unit_usec <= 0) return 0;
    return 1;
}


static Direction random_direction(void) {
    return (rand() % 2 == 0) ? DIRECTION_UP : DIRECTION_DOWN;
}


static Customer *create_customers(int n) {
    Customer *customers = calloc((size_t) n, sizeof(Customer));
    if (!customers) return NULL;

    for (int i = 0; i < n; i++) {
        char buf[16];
        snprintf(buf, sizeof(buf), "C%d", i);
        customers[i].name = strdup(buf);
        if (!customers[i].name) {
            for (int j = 0; j < i; j++) free(customers[j].name);
            free(customers);
            return NULL;
        }
    }
    return customers;
}


static void free_customers(Customer *customers, int n) {
    for (int i = 0; i < n; i++) free(customers[i].name);
    free(customers);
}


static void set_customer(Customer *customers, int i, Direction dir, int arrival_time) {
    customers[i].direction = dir;
    customers[i].arrival_time = arrival_time;
}


static void run_case(const char *case_name, const StairConfig *cfg, Customer *customers) {
    printf("\n============================\n");
    printf("Test case: %s\n", case_name);
    printf(" - total_customers: %d\n", cfg->total_customers);
    printf(" - total_stair_steps: %d\n", cfg->total_stair_steps);
    printf(" - seed: %u\n", cfg->seed);
    printf(" - max_batch_size: %d\n", cfg->max_batch_size);
    printf(" - max_consecutive_batches: %d\n", cfg->max_consecutive_batches);
    printf(" - unit_usec: %d\n", cfg->unit_usec);
    printf(" - show_diagram: %d\n", cfg->show_diagram);
    printf("============================\n");

    ThreadManager *m = thread_manager_create(cfg);
    thread_manager_run(m, customers);
    thread_manager_destroy(m);
}


// Fixed workloads (corner cases)

// 1) Minimum bounds: catches off-by-one issues
static void fill_minimum(Customer *customers) {
    set_customer(customers, 0, DIRECTION_UP, 0);
}

// 2) All one direction: checks no dependency on "both directions exist"
static void fill_all_up(Customer *customers, int n) {
    for (int i = 0; i < n; i++) set_customer(customers, i, DIRECTION_UP, i % 3);
}

// 3) Mixed directions, same arrival tick: stresses deadlock prevention
static void fill_mixed_same_arrival(Customer *customers, int n, int tick) {
    for (int i = 0; i < n; i++) {
        Direction dir = (i % 2 == 0) ? DIRECTION_UP : DIRECTION_DOWN;
        set_customer(customers, i, dir, tick);
    }
}

// 4) Alternating arrivals and directions: checks basic scheduling correctness
static void fill_alternating_arrivals(Customer *customers, int n) {
    for (int i = 0; i < n; i++) {
        Direction dir = (i % 2 == 0) ? DIRECTION_UP : DIRECTION_DOWN;
        set_customer(customers, i, dir, i / 2);
    }
}

// 5) One side flood then late opposite: stresses starvation prevention
static void fill_up_then_late_down(Customer *customers, int n, int late_tick) {
    int up_count = n - 1;
    for (int i = 0; i < up_count; i++) set_customer(customers, i, DIRECTION_UP, i % 2);
    set_customer(customers, n - 1, DIRECTION_DOWN, late_tick);
}

// 6) Strict switching settings workload: designed for max_batch=1, max_consec=1
static void fill_switch_every_time(Customer *customers, int n) {
    for (int i = 0; i < n; i++) {
        Direction dir = (i % 2 == 0) ? DIRECTION_UP : DIRECTION_DOWN;
        set_customer(customers, i, dir, i % 2);
    }
}

// Random workload
static void fill_random(Customer *customers, int n, int max_arrival_tick) {
    for (int i = 0; i < n; i++) {
        set_customer(customers, i, random_direction(), rand() % (max_arrival_tick + 1));
    }
}


static int run_suite(int unit_usec, int show_diagram) {
    const unsigned int base_seed = 42;

    // Case 1: minimum bounds
    {
        StairConfig cfg = {1, 1, base_seed, 1, 1, unit_usec, show_diagram};
        Customer *c = create_customers(cfg.total_customers);
        if (!c) return 1;
        fill_minimum(c);
        run_case("Minimum bounds (total_customers=1, total_stair_steps=1)", &cfg, c);
        free_customers(c, cfg.total_customers);
    }

    // Case 2: all UP
    {
        StairConfig cfg = {12, 7, base_seed + 1, 4, 3, unit_usec, show_diagram};
        Customer *c = create_customers(cfg.total_customers);
        if (!c) return 1;
        fill_all_up(c, cfg.total_customers);
        run_case("All UP customers", &cfg, c);
        free_customers(c, cfg.total_customers);
    }

    // Case 3: mixed directions, same arrival tick (tick 0)
    {
        StairConfig cfg = {10, 7, base_seed + 2, 4, 2, unit_usec, show_diagram};
        Customer *c = create_customers(cfg.total_customers);
        if (!c) return 1;
        fill_mixed_same_arrival(c, cfg.total_customers, 0);
        run_case("Mixed directions, same arrival tick", &cfg, c);
        free_customers(c, cfg.total_customers);
    }

    // Case 4: alternating arrivals
    {
        StairConfig cfg = {14, 8, base_seed + 3, 3, 3, unit_usec, show_diagram};
        Customer *c = create_customers(cfg.total_customers);
        if (!c) return 1;
        fill_alternating_arrivals(c, cfg.total_customers);
        run_case("Alternating arrivals and directions", &cfg, c);
        free_customers(c, cfg.total_customers);
    }

    // Case 5: UP flood then late DOWN
    {
        StairConfig cfg = {15, 10, base_seed + 4, 5, 2, unit_usec, show_diagram};
        Customer *c = create_customers(cfg.total_customers);
        if (!c) return 1;
        fill_up_then_late_down(c, cfg.total_customers, 8);
        run_case("UP flood then late DOWN", &cfg, c);
        free_customers(c, cfg.total_customers);
    }

    // Case 6: strict switching (max_batch=1, max_consec=1)
    {
        StairConfig cfg = {16, 6, base_seed + 5, 1, 1, unit_usec, show_diagram};
        Customer *c = create_customers(cfg.total_customers);
        if (!c) return 1;
        fill_switch_every_time(c, cfg.total_customers);
        run_case("Strict switching (max_batch_size=1, max_consecutive_batches=1)", &cfg, c);
        free_customers(c, cfg.total_customers);
    }

    // Case 7: maximum bounds + random
    {
        StairConfig cfg = {30, 13, base_seed + 6, 6, 2, unit_usec, show_diagram};
        Customer *c = create_customers(cfg.total_customers);
        if (!c) return 1;
        srand(cfg.seed);
        fill_random(c, cfg.total_customers, cfg.total_customers / 2);
        run_case("Max bounds random workload (total_customers=30, total_stair_steps=13)", &cfg, c);
        free_customers(c, cfg.total_customers);
    }

    return 0;
}


static void run_random_default(void) {
    StairConfig cfg = {
        .total_customers = 20,
        .total_stair_steps = 13,
        .seed = (unsigned int) time(NULL),
        .max_batch_size = 6,
        .max_consecutive_batches = 2,
        .unit_usec = 100000,
        .show_diagram = 0
    };

    Customer *customers = create_customers(cfg.total_customers);
    if (!customers) return;

    srand(cfg.seed);
    fill_random(customers, cfg.total_customers, cfg.total_customers / 2);
    run_case("Random workload (default)", &cfg, customers);
    free_customers(customers, cfg.total_customers);
}


int main(int argc, char **argv) {
    // No-arg mode: random default
    if (argc == 1) {
        run_random_default();
        return 0;
    }

    // Suite mode
    if (argc >= 2 && strcmp(argv[1], "suite") == 0) {
        int unit_usec = 100000;
        int show_diagram = 0;
        if (argc >= 3) unit_usec = parse_int(argv[2]);
        if (argc >= 4) show_diagram = parse_int(argv[3]);

        if (unit_usec <= 0 || (show_diagram != 0 && show_diagram != 1)) {
            print_usage(argv[0]);
            return 1;
        }
        return run_suite(unit_usec, show_diagram);
    }

    // Custom random mode
    if (argc < 7) {
        print_usage(argv[0]);
        return 1;
    }

    StairConfig cfg;
    cfg.total_customers = parse_int(argv[1]);
    cfg.total_stair_steps = parse_int(argv[2]);
    cfg.seed = (unsigned int) parse_int(argv[3]);
    cfg.max_batch_size = parse_int(argv[4]);
    cfg.max_consecutive_batches = parse_int(argv[5]);
    cfg.unit_usec = parse_int(argv[6]);
    cfg.show_diagram = (argc >= 8) ? parse_int(argv[7]) : 0;

    if (!is_valid_config(&cfg) || (cfg.show_diagram != 0 && cfg.show_diagram != 1)) {
        printf("Invalid arguments.\n");
        print_usage(argv[0]);
        return 1;
    }

    Customer *customers = create_customers(cfg.total_customers);
    if (!customers) return 1;

    srand(cfg.seed);
    fill_random(customers, cfg.total_customers, cfg.total_customers / 2);
    run_case("Random workload (CLI)", &cfg, customers);
    free_customers(customers, cfg.total_customers);

    return 0;
}
