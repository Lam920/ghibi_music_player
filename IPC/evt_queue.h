#ifndef EVT_QUEUE_H
#define EVT_QUEUE_H

#include <stdint.h>
#include <stdlib.h>
#include <stdio.h>
#include <stdbool.h>
#include "ipc_protocol.h"

#define EVT_QUEUE_SIZE  16

/* Event queue struct ~ circular buffer style 
    * @param events: array of event wait for processing
    * @param head: index of the next event to be processed
    * @param tail: index of the next free slot to add a new event
    * No need for mutex because UDS is single-threaded and
    * event queue is only used in the bus daemon.
*/
typedef struct {
    ipc_event_t events[EVT_QUEUE_SIZE];
    uint8_t head,tail;
} evt_queue_t;

void evt_queue_init(evt_queue_t *q);

/* Check queue is empty or not
    * @param q: pointer to the event queue
    * @return: true if empty, false otherwise
*/
bool evt_queue_is_empty(evt_queue_t *q);
bool evt_queue_is_full(evt_queue_t *q);
void evt_queue_push(evt_queue_t *q, ipc_event_t evt);
void evt_queue_pop(evt_queue_t *q, ipc_event_t *evt);

#endif