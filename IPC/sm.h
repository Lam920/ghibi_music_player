#ifndef SM_H
#define SM_H

#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include "ipc_protocol.h"

#define SM_ENTRY_SIG  ((event_type_t)0xFD)
#define SM_EXIT_SIG   ((event_type_t)0xFE)

typedef enum {
    SM_HANDLED = 0, // Event that is handled internally
    SM_IGNORED, // Event that is ignored
    SM_TRANS // Event that causes a state transition
} sm_status_t;

typedef struct Fsm Fsm;
typedef sm_status_t (*StateHandler)(Fsm *sm, ipc_event_t *evt);

struct Fsm {
    StateHandler state;
};

/* Transition to a new state, default return SM_TRANS ~ transition success */
#define TRAN(me, target_) (((Fsm *)me)->state = (StateHandler)(target_), SM_TRANS)

/* Get pointer to outer struct from embedded Fsm pointer */
#define FSM_CONTAINER_OF(fsm_ptr, outer_type) \
    ((outer_type *)((char *)(fsm_ptr) - offsetof(outer_type, fsm)))

void Fsm_ctor(Fsm *me, StateHandler initial_state);
void Fsm_init(Fsm *me);
void Fsm_dispatch(Fsm *me, ipc_event_t *evt);



#endif