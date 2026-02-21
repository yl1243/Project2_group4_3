// Group 4 Project 2

// Exposes the thread manager interface and test-facing data structures

#ifndef PROJECT_2_THREAD_MANAGER_H
#define PROJECT_2_THREAD_MANAGER_H

#include <pthread.h>
#include <semaphore.h>
#include "customer.h"
#include "linked_list.h"


// Simulation parameters @Qingzheng @Yujie
typedef struct {
    int total_customers;
    int total_stair_steps;

    unsigned int seed; // Used in lottery scheduling
    int max_batch_size; // Max number of customers allowed in one batch
    int max_consecutive_batches; // Max number of consecutive batches in the same direction to prevent starvation
    int unit_usec; // Microseconds per tick
    int show_diagram; // Whether to print the stair diagram each tick (1 = yes, 0 = no)
} StairConfig;


// The manager shared by all threads @Qingzheng @Yujie
typedef struct {
    const StairConfig *config;

    // pthread variables:
    pthread_mutex_t scheduler_mutex; // protects scheduling state: queues, direction, batch counts, finished count
    pthread_cond_t stairs_state_changed; // condition var to sleep/wake the scheduler thread
    pthread_mutex_t customer_state_mutex; // protects per-customer fields (current_step)
    pthread_mutex_t print_mutex; // prevent printing interference

    // Semaphores
    sem_t stair_capacity_semaphore; // initialized to total_stair_steps; enforces people on stairs not exceeding maximum
    sem_t stair_entry_semaphore; // initialized to 1; enforces one customer on step 1 at a time

    // Empty-initialized variables:
    Direction current_direction;

    // Queues
    Queue *waiting_to_go_up_customers;
    Queue *waiting_to_go_down_customers;

    // Track: each batch can only allow a certain number of customers to pass.
    // This variable tracks how many customers that are in the current batch are not yet on the stairs.
    int current_batch_not_on_stairs_yet_count;

    // Track: how many consecutive same direction batches (to prevent starvation)
    int current_direction_batch_count;

    // Track: how many customers have finished (termination condition)
    int customers_finished_count;

    // Track: count of customers currently on stairs
    int on_stairs_count;

    // Pointer to the customers array so threads can access it
    Customer *customers;

    // Global tick counter for logging
    int global_tick;
} ThreadManager;


ThreadManager *thread_manager_create(const StairConfig *config);

void thread_manager_destroy(ThreadManager *manager);

void thread_manager_run(ThreadManager *manager, Customer *customers);

#endif // PROJECT_2_THREAD_MANAGER_H
