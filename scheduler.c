#include <stdio.h>
#include <stdlib.h>
#include <math.h>

#define ALPHA 0.6
#define AGING_THRESHOLD 2.0
#define SCALE_FACTOR 3
#define MAX_BONUS 10

// ── Process ───────────────────────────────────────────────────────

typedef struct Process {
    int arrival_time;
    int remaining;

    double EBT;
    double effective_burst;
    double snapshot_EBT;

    double vruntime;
    int last_exec_time;
    int preempt_streak;

    int completion_time;
    int turnaround_time;
    int waiting_time;

    struct Process* next;
} Process;

// ── Queue ─────────────────────────────────────────────────────────

typedef struct {
    Process* head;
    Process* tail;
    int size;
} Queue;

// ── Basic Queue Operations ───────────────────────────────────────────────────────── 

void init_queue(Queue* q) {
    q->head = NULL;
    q->tail = NULL;
    q->size = 0;
}

void push_back(Queue* q, Process* p) {
    p->next = NULL;

    if (q->head == NULL)
        q->head = q->tail = p;
    else {
        q->tail->next = p;
        q->tail = p;
    }

    q->size++;
}

Process* pop(Queue* q) {
    if (q->head == NULL) return NULL;

    Process* p = q->head;
    q->head = p->next;

    if (q->head == NULL)
        q->tail = NULL;

    p->next = NULL;
    q->size--;
    return p;
}

void remove_process(Queue* q, Process* target) {
    Process* prev = NULL;
    Process* curr = q->head;

    while (curr != NULL && curr != target) {
        prev = curr;
        curr = curr->next;
    }

    if (curr == NULL) return;

    if (prev == NULL)
        q->head = curr->next;
    else
        prev->next = curr->next;

    if (curr->next == NULL)
        q->tail = prev;

    curr->next = NULL;
    q->size--;
}


double key_effective_burst(Process* p) { return p->effective_burst; }
double key_snapshot_ebt(Process* p)    { return p->snapshot_EBT; }

void insert_sorted(Queue* q, Process* p, double (*key)(Process*)) {
    Process* prev = NULL;
    Process* curr = q->head;

    while (curr != NULL && key(curr) <= key(p)) {
        prev = curr;
        curr = curr->next;
    }

    p->next = curr;

    if (prev == NULL)
        q->head = p;
    else
        prev->next = p;

    if (p->next == NULL)
        q->tail = p;

    q->size++;
}

// ── TIME QUANTUM ──────────────────────────────────────────────────

int compute_TQ(Queue* ref) {
    if (ref->size == 0) return 1;

    int index = (int)(0.8 * ref->size);
    Process* curr = ref->head;

    for (int i = 0; i < index; i++)
        curr = curr->next;

    return (int)(curr->snapshot_EBT);
}

// ── EBT UPDATE ────────────────────────────────────────────────────

void update_ebt(Process* p, int execute_time, int TQ) {

    if (execute_time < TQ) {
        p->preempt_streak = 0;

        p->EBT = ALPHA * execute_time + (1 - ALPHA) * p->EBT;
    }
    else {
        p->preempt_streak++;

        if (p->preempt_streak >= 3)
            return;

        double confidence = (double)TQ / (TQ + p->remaining);
        double alpha_eff = ALPHA * confidence;

        p->EBT = alpha_eff * execute_time + (1 - alpha_eff) * p->EBT;
    }

    p->effective_burst = p->EBT;
}

// ── AGING ────────────────────────────────────────────────────

void apply_aging(Queue* ready, int current_time, int tq_count, int k){
    Process* p = ready->head;

    while(p != NULL){
        Process* next = p->next;

        int waiting_time = current_time - p->last_exec_time;
        double denom = p->EBT * (1 + p->vruntime);
        if (denom <= 0) denom = 1;

        double metric = waiting_time / denom;
        int bonus = (int)fmin(MAX_BONUS, metric * SCALE_FACTOR);
    
        if(metric > AGING_THRESHOLD){
            p->effective_burst = fmax(1, p->remaining - bonus);
            
            remove_process(ready, p);
            insert_sorted(ready, p, key_effective_burst);
        }
        p = next;
    }
}

// ── MAJOR RECALIBRATION ───────────────────────────────────────────

void major_recalibration(Queue* ref) {
    Process* curr = ref->head;
    while (curr != NULL) {
        curr->snapshot_EBT = curr->EBT;
        curr = curr->next;
    }

    Queue temp;
    init_queue(&temp);

    while (ref->head != NULL) {
        Process* p = pop(ref);
        insert_sorted(&temp, p, key_snapshot_ebt);
    }

    *ref = temp;
}

void handle_arrivals(Queue* ready, Queue* ref, Process* all[], int n, int current_time, int* arrival_count)
{
    for (int i = 0; i < n; i++) {

        Process* p = all[i];

        if (p->arrival_time == current_time) {

            // Insert into ready queue (sorted by effective_burst)
            insert_sorted(ready, p, key_effective_burst);

            // Insert into reference queue (sorted by snapshot_EBT)
            insert_sorted(ref, p, key_snapshot_ebt);

            (*arrival_count)++;
        }
    }
}

void scheduler_loop(Queue* ready, Queue* ref, Process* all[], int n)
{
    int current_time = 0;
    int tq_count = 0;
    int arrival_count = 0;

    int completed = 0;

    // Initial arrival handling
    handle_arrivals(ready, ref, all, n, current_time, &arrival_count);

    int TQ = compute_TQ(ref);

    while (completed < n) {

        // If ready queue empty → jump time
        if (ready->head == NULL) {
            current_time++;
            handle_arrivals(ready, ref, all, n, current_time, &arrival_count);
            continue;
        }

        int k = (int)fmax(2, 0.1 * ready->size);

        // Recompute TQ if needed
        if ((tq_count > 0 && tq_count % k == 0) || arrival_count >= k) {
            TQ = compute_TQ(ref);
            arrival_count = 0;
        }

        // Major recalibration
        if (tq_count > 0 && tq_count % (10 * k) == 0) {
            major_recalibration(ref);
        }

        // Pick process
        Process* p = pop(ready);

        int execute_time = (p->remaining < TQ) ? p->remaining : TQ;

        // Simulate execution
        current_time += execute_time;
        p->remaining -= execute_time;
        p->vruntime += execute_time;

        // Update EBT
        update_ebt(p, execute_time, TQ);

        tq_count++;

        // Handle arrivals during execution window
        handle_arrivals(ready, ref, all, n, current_time, &arrival_count);

        // Continuation rule
        if (p->remaining > 0 && p->remaining <= TQ / 3) {
            current_time += p->remaining;
            p->vruntime += p->remaining;
            p->remaining = 0;
        }

        if (p->remaining == 0) {
            record_completion(p, current_time);
            remove_process(ref, p);
            completed++;
        }
        else {
            if (tq_count % (3 * k) == 0) {
                apply_aging(ready, current_time, tq_count, k);
            }
            else {
                push_back(ready, p);
            }
        }

        p->last_exec_time = current_time;
    }
}

void record_completion(Process* p, int current_time)
{
    p->completion_time = current_time;
    p->turnaround_time = p->completion_time - p->arrival_time;
    p->waiting_time = p->turnaround_time - p->vruntime;
}

void print_summary(Process* all[], int n)
{
    double total_tat = 0;
    double total_wt = 0;

    printf("\n===== PROCESS SUMMARY =====\n");
    printf("Proc\tAT\tCT\tTAT\tWT\n");

    for (int i = 0; i < n; i++) {
        Process* p = all[i];

        printf("P%d\t%d\t%d\t%d\t%d\n",
               i,
               p->arrival_time,
               p->completion_time,
               p->turnaround_time,
               p->waiting_time);

        total_tat += p->turnaround_time;
        total_wt += p->waiting_time;
    }

    printf("\nAverage Turnaround Time: %.2f\n", total_tat / n);
    printf("Average Waiting Time   : %.2f\n", total_wt / n);
}