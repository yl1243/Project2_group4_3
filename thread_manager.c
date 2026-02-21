// Group 4 Project 2

/* Ideas:
Prevents deadlock: one direction at a time.
Prevents starvation: use bounded lottery scheduling
Efficiency: batch size proportional to demand
 */

#include "thread_manager.h"
#include "linked_list.h"
#include <pthread.h>
#include <semaphore.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <unistd.h>
#include <string.h>


// [Exposed]
// Create a thread manager @Qingzheng @Yujie
ThreadManager *thread_manager_create(const StairConfig *config) {
    ThreadManager *manager = malloc(sizeof(ThreadManager));
    manager->config = config;

    // Initialize pthread variables:
    pthread_mutex_init(&manager->scheduler_mutex, NULL);
    pthread_cond_init(&manager->stairs_state_changed, NULL);
    pthread_mutex_init(&manager->customer_state_mutex, NULL);
    pthread_mutex_init(&manager->print_mutex, NULL);

    // Initialize semaphores:
    sem_init(&manager->stair_capacity_semaphore, 0, config->total_stair_steps);
    sem_init(&manager->stair_entry_semaphore, 0, 1);

    // Initialize Empty-initialized variables:
    manager->current_direction = DIRECTION_NONE;
    manager->current_batch_not_on_stairs_yet_count = 0;
    manager->current_direction_batch_count = 0;
    manager->customers_finished_count = 0;
    manager->on_stairs_count = 0;
    manager->customers = NULL;
    manager->global_tick = 0;

    // Initialize queues:
    manager->waiting_to_go_up_customers = queue_create();
    manager->waiting_to_go_down_customers = queue_create();

    // Set random seed for lottery scheduling
    srand(config->seed);

    return manager;
}


// [Exposed]
// Destroy a thread manager @Qingzheng @Yujie
void thread_manager_destroy(ThreadManager *manager) {
    // Destroy pthread variables:
    pthread_mutex_destroy(&manager->scheduler_mutex);
    pthread_cond_destroy(&manager->stairs_state_changed);
    pthread_mutex_destroy(&manager->customer_state_mutex);
    pthread_mutex_destroy(&manager->print_mutex);

    // Destroy semaphores:
    sem_destroy(&manager->stair_capacity_semaphore);
    sem_destroy(&manager->stair_entry_semaphore);

    // Destroy queues:
    queue_destroy(manager->waiting_to_go_up_customers);
    queue_destroy(manager->waiting_to_go_down_customers);

    free(manager);
}


// Logging @Qingzheng
void print(ThreadManager *manager, const char *format, ...) {
    pthread_mutex_lock(&manager->print_mutex);
    va_list args;
    va_start(args, format);
    vprintf(format, args);
    va_end(args);
    pthread_mutex_unlock(&manager->print_mutex);
}


// Thread argument wrapper @Yujie
typedef struct {
    ThreadManager *manager;
    Customer *customer;
} StairThreadArg;


// Customer arrival thread function @Yujie
// Each customer gets one of these threads. The thread sleeps for
// arrival_time ticks, then enqueues the customer to the appropriate
// waiting queue and signals the scheduler condition variable.
static void *customer_arrival_thread(void *arg) {
    StairThreadArg *a = arg;
    ThreadManager *manager = a->manager;
    Customer *customer = a->customer;
    free(a); // Free the argument struct now that we have local copies

    // Sleep to simulate the customer arriving at their arrival_time
    if (customer->arrival_time > 0) {
        usleep(customer->arrival_time * manager->config->unit_usec);
    }

    // Lock scheduler_mutex, enqueue, signal, unlock
    pthread_mutex_lock(&manager->scheduler_mutex);

    customer->actual_arrival_tick = manager->global_tick;

    if (customer->direction == DIRECTION_UP) {
        queue_enqueue(manager->waiting_to_go_up_customers, customer);
    } else {
        queue_enqueue(manager->waiting_to_go_down_customers, customer);
    }

    print(manager, "Tick %d: Customer %s arrives waiting to go %s\n",
          customer->actual_arrival_tick, customer->name,
          customer->direction == DIRECTION_UP ? "UP" : "DOWN");

    pthread_cond_signal(&manager->stairs_state_changed);
    pthread_mutex_unlock(&manager->scheduler_mutex);

    return NULL;
}


// Customer on-stairs thread function @Yujie
// Simulates one customer walking across the staircase step by step.
// Uses stair_entry_semaphore to pipeline entry, and
// stair_capacity_semaphore to cap total occupancy.
// Signals the scheduler when finished.
static void *customer_on_stairs_thread(void *arg) {
    StairThreadArg *a = arg;
    ThreadManager *manager = a->manager;
    Customer *customer = a->customer;
    free(a);

    const int total_stair_steps = manager->config->total_stair_steps;
    const int unit = manager->config->unit_usec;

    // Wait for stair capacity (at most S people on stairs at once)
    sem_wait(&manager->stair_capacity_semaphore);

    // Wait for step 1 to be free
    sem_wait(&manager->stair_entry_semaphore);

    // Record response time (time from arrival to first step on stairs)
    pthread_mutex_lock(&manager->scheduler_mutex);
    customer->response_time = manager->global_tick - customer->actual_arrival_tick;
    pthread_mutex_unlock(&manager->scheduler_mutex);

    print(manager, "Tick %d: Customer %s starts going %s (step 1/%d)\n",
          manager->global_tick, customer->name,
          customer->direction == DIRECTION_UP ? "UP" : "DOWN", total_stair_steps);

    // Step 1: customer is now on step 1
    pthread_mutex_lock(&manager->customer_state_mutex);
    customer->current_step = 1;
    pthread_mutex_unlock(&manager->customer_state_mutex);

    // Sleep for one tick on step 1
    usleep(unit);

    // Move off step 1 -> release stair_entry_semaphore so next customer can enter
    sem_post(&manager->stair_entry_semaphore);

    // Continue walking steps 2 through total_stair_steps
    for (int step = 2; step <= total_stair_steps; step++) {
        pthread_mutex_lock(&manager->customer_state_mutex);
        customer->current_step = step;
        pthread_mutex_unlock(&manager->customer_state_mutex);

        usleep(unit);
    }

    // Customer finished crossing the stairs
    print(manager, "Tick %d: Customer %s finished going %s\n",
          manager->global_tick, customer->name,
          customer->direction == DIRECTION_UP ? "UP" : "DOWN");

    // Release stair capacity
    sem_post(&manager->stair_capacity_semaphore);

    // Update shared state under scheduler_mutex
    pthread_mutex_lock(&manager->scheduler_mutex);

    customer->turnaround_time = manager->global_tick - customer->actual_arrival_tick;

    pthread_mutex_lock(&manager->customer_state_mutex);
    customer->current_step = 0; // Off stairs
    pthread_mutex_unlock(&manager->customer_state_mutex);

    manager->on_stairs_count--;
    manager->customers_finished_count++;

    pthread_cond_signal(&manager->stairs_state_changed);
    pthread_mutex_unlock(&manager->scheduler_mutex);

    return NULL;
}


// Stair diagram printer thread function @Qingzheng
// Runs its own tick loop. Needs print_mutex.
// Each tick it reads all customers' current_step (under customer_state_mutex) and prints an ASCII diagram.
// Terminates when all customers finish.
static void *stair_diagram_printer_thread(void *arg) {
    ThreadManager *manager = arg;
    const int total_stair_steps = manager->config->total_stair_steps;
    const int total_customers = manager->config->total_customers;
    const int unit = manager->config->unit_usec;

    while (1) {
        usleep(unit);

        // Check termination
        pthread_mutex_lock(&manager->scheduler_mutex);
        int finished = manager->customers_finished_count;
        int tick = manager->global_tick;
        pthread_mutex_unlock(&manager->scheduler_mutex);

        if (finished >= total_customers) {
            break;
        }

        // Read customer positions
        pthread_mutex_lock(&manager->customer_state_mutex);

        // Build diagram string: for each step, find who is on it
        pthread_mutex_lock(&manager->print_mutex);
        printf("\n=== Tick %d ===\n", tick);
        for (int s = total_stair_steps; s >= 1; --s) {
            char occupant[16];
            strcpy(occupant, "    ");
            for (int c = 0; c < total_customers; ++c) {
                if (manager->customers[c].current_step == s) {
                    snprintf(occupant, sizeof(occupant), "%-4s", manager->customers[c].name);
                    break;
                }
            }
            printf("  Step %2d: [%s]", s, occupant);
            if (strcmp(occupant, "    ") != 0) {
                // Find the customer to get direction
                for (int c = 0; c < total_customers; ++c) {
                    if (manager->customers[c].current_step == s) {
                        printf(" %s", manager->customers[c].direction == DIRECTION_UP ? "^" : "v");
                        break;
                    }
                }
            }
            printf("\n");
        }

        pthread_mutex_unlock(&manager->customer_state_mutex);

        // Print waiting queues info
        pthread_mutex_lock(&manager->scheduler_mutex);
        printf("  Waiting UP: %d  |  Waiting DOWN: %d  |  On stairs: %d\n",
               queue_size(manager->waiting_to_go_up_customers),
               queue_size(manager->waiting_to_go_down_customers),
               manager->on_stairs_count);
        pthread_mutex_unlock(&manager->scheduler_mutex);

        printf("===============\n");
        pthread_mutex_unlock(&manager->print_mutex);
    }

    return NULL;
}


// Tick counter thread function @Yujie
// Continuously increments the global tick counter once per unit time.
// Terminates when all customers have finished.
static void *tick_counter_thread(void *arg) {
    ThreadManager *manager = arg;
    const int unit = manager->config->unit_usec;

    while (1) {
        usleep(unit);

        pthread_mutex_lock(&manager->scheduler_mutex);
        manager->global_tick++;
        int finished = manager->customers_finished_count;
        pthread_mutex_unlock(&manager->scheduler_mutex);

        if (finished >= manager->config->total_customers) {
            break;
        }
    }

    return NULL;
}


// Decide the next direction using bounded lottery scheduling @Qingzheng @Yujie
// Must be called with scheduler_mutex held.
// Returns the chosen direction, or DIRECTION_NONE if both queues empty.
static Direction decide_next_direction(ThreadManager *manager) {
    const int up_waiting = queue_size(manager->waiting_to_go_up_customers);
    const int down_waiting = queue_size(manager->waiting_to_go_down_customers);

    if (up_waiting == 0 && down_waiting == 0) {
        return DIRECTION_NONE;
    }
    if (up_waiting == 0) {
        return DIRECTION_DOWN;
    }
    if (down_waiting == 0) {
        return DIRECTION_UP;
    }

    // Both queues have customers: lottery with starvation prevention
    Direction next_direction = (rand() % 2 == 0) ? DIRECTION_UP : DIRECTION_DOWN;

    // If same direction has been served too many times consecutively, force a switch
    if (manager->current_direction == next_direction &&
        manager->current_direction_batch_count >= manager->config->max_consecutive_batches) {
        next_direction = (Direction) (-(int) next_direction); // Flip direction
    }

    return next_direction;
}


// [Exposed]
// Main runner @Qingzheng @Yujie
// Creates all threads and acts as the scheduler
void thread_manager_run(ThreadManager *manager, Customer *customers) {
    if (!manager || !customers) {
        return;
    }

    const int total_customers = manager->config->total_customers;
    const int total_stair_steps = manager->config->total_stair_steps;

    // Initialize customer fields
    manager->customers = customers;
    for (int i = 0; i < total_customers; ++i) {
        customers[i].turnaround_time = -1;
        customers[i].response_time = -1;
        customers[i].current_step = 0;
        customers[i].actual_arrival_tick = 0;
    }

    // Start tick counter thread
    pthread_t tick_tid;
    pthread_create(&tick_tid, NULL, tick_counter_thread, manager);

    // Start diagram printer thread (optional)
    pthread_t diagram_tid;
    if (manager->config->show_diagram) {
        pthread_create(&diagram_tid, NULL, stair_diagram_printer_thread, manager);
    }

    // Start arrival threads (one per customer)
    pthread_t *arrival_tids = malloc(sizeof(pthread_t) * total_customers);
    for (int i = 0; i < total_customers; ++i) {
        StairThreadArg *arg = malloc(sizeof(StairThreadArg));
        arg->manager = manager;
        arg->customer = &customers[i];
        pthread_create(&arrival_tids[i], NULL, customer_arrival_thread, arg);
    }

    // Stair-crossing thread IDs: we track them to join later
    pthread_t *stair_tids = malloc(sizeof(pthread_t) * total_customers);
    int stair_tid_count = 0;

    // Scheduler Loop: Blocks on condition variable. When woken, decides direction and batch size,
    // creates threads that represent stair-crossing customers one per tick, loops until all customers have concluded.
    pthread_mutex_lock(&manager->scheduler_mutex);

    while (manager->customers_finished_count < total_customers) {
        // If no batch is in progress and stairs are empty, try to start a new batch
        if (manager->current_batch_not_on_stairs_yet_count == 0 && manager->on_stairs_count == 0) {
            Direction next = decide_next_direction(manager);
            if (next == DIRECTION_NONE) {
                // No customers waiting; block until an arrival or finish event
                pthread_cond_wait(&manager->stairs_state_changed, &manager->scheduler_mutex);
                continue;
            }

            // Set up new batch
            if (next != manager->current_direction) {
                manager->current_direction_batch_count = 0;
            }
            manager->current_direction = next;
            manager->current_direction_batch_count++;

            int waiting = (next == DIRECTION_UP)
                              ? queue_size(manager->waiting_to_go_up_customers)
                              : queue_size(manager->waiting_to_go_down_customers);
            int batch_size = waiting;
            if (batch_size > manager->config->max_batch_size) {
                batch_size = manager->config->max_batch_size;
            }
            if (batch_size > total_stair_steps) { // Batch size also capped at total_stair_steps
                batch_size = total_stair_steps;
            }
            manager->current_batch_not_on_stairs_yet_count = batch_size;

            print(manager, "Tick %d: New batch direction %s with batch size %d\n",
                  manager->global_tick,
                  next == DIRECTION_UP ? "UP" : "DOWN", batch_size);
        }

        // Create one thread per stair-crossing customer remaining in the batch,
        // one at a time, with a tick of sleep in between.
        while (manager->current_batch_not_on_stairs_yet_count > 0) {
            Queue *q = (manager->current_direction == DIRECTION_UP)
                           ? manager->waiting_to_go_up_customers
                           : manager->waiting_to_go_down_customers;

            if (queue_is_empty(q)) {
                // No possible: queue empty?
                manager->current_batch_not_on_stairs_yet_count = 0;
                break;
            }

            Customer *customer = queue_dequeue(q);
            manager->on_stairs_count++;
            manager->current_batch_not_on_stairs_yet_count--;

            StairThreadArg *arg = malloc(sizeof(StairThreadArg));
            arg->manager = manager;
            arg->customer = customer;
            pthread_create(&stair_tids[stair_tid_count], NULL, customer_on_stairs_thread, arg);
            stair_tid_count++;

            // Release the mutex while we sleep one tick so other threads can run
            pthread_mutex_unlock(&manager->scheduler_mutex);
            usleep(manager->config->unit_usec);
            pthread_mutex_lock(&manager->scheduler_mutex);
        }

        // Batch has been fully launched; wait for stairs to empty before next batch
        // or wait for new arrivals if nothing is happening
        pthread_cond_wait(&manager->stairs_state_changed, &manager->scheduler_mutex);
    }

    pthread_mutex_unlock(&manager->scheduler_mutex);

    // Join all arrival threads
    for (int i = 0; i < total_customers; i++) {
        pthread_join(arrival_tids[i], NULL);
    }

    // Join all stair-crossing threads
    for (int i = 0; i < stair_tid_count; i++) {
        pthread_join(stair_tids[i], NULL);
    }

    // Join tick counter and diagram printer threads
    pthread_join(tick_tid, NULL);
    if (manager->config->show_diagram) {
        pthread_join(diagram_tid, NULL);
    }

    // Print final stats
    print(manager, "\nSimulation finished at tick %d\n", manager->global_tick);
    int total_turnaround_time = 0, total_response_time = 0;
    for (int i = 0; i < total_customers; ++i) {
        Customer *c = &customers[i];
        print(manager, "Customer %s: turnaround time = %d, response time = %d\n",
              c->name, c->turnaround_time, c->response_time);
        total_turnaround_time += c->turnaround_time;
        total_response_time += c->response_time;
    }
    print(manager, "Average turnaround time = %.3f\n", (double) total_turnaround_time / total_customers);
    print(manager, "Average response time = %.3f\n", (double) total_response_time / total_customers);

    // Cleanup
    free(arrival_tids);
    free(stair_tids);
}
