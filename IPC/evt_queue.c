#include "evt_queue.h"

void evt_queue_init(evt_queue_t *q) {
    q->head = q->tail = 0;
}

bool evt_queue_is_empty(evt_queue_t *q) {
    return q->head == q->tail;
}

bool evt_queue_is_full(evt_queue_t *q) {
    return ((q->tail + 1) % EVT_QUEUE_SIZE) == q->head;
}

void evt_queue_push(evt_queue_t *q, ipc_event_t evt) {
    if (evt_queue_is_full(q)) {
        printf("[event_queue] Warning: queue is full, drop event type=%d at index: %d\n", evt.type, q->head);
        q->head = (q->head + 1) % EVT_QUEUE_SIZE;  /* drop oldest event */
    }
    q->events[q->tail] = evt;
    q->tail = (q->tail + 1) % EVT_QUEUE_SIZE;
}

/*
    Event might be overwritten so need to copy to evt.
*/
void evt_queue_pop(evt_queue_t *q, ipc_event_t *evt) {
    if (evt_queue_is_empty(q)) {
        printf("[event_queue] Warning: queue is empty, cannot pop event\n");
        return;
    }
    *evt = q->events[q->head];
    q->head = (q->head + 1) % EVT_QUEUE_SIZE;
}