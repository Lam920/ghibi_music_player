#include "sm.h"

static ipc_event_t entryEvt = {
    .magic = IPC_MAGIC,
    .type = SM_ENTRY_SIG,
    .timestamp = 0,
    .payload_len = 0
};

static ipc_event_t exitEvt = {
    .magic = IPC_MAGIC,
    .type = SM_EXIT_SIG,
    .timestamp = 0,
    .payload_len = 0
};


void Fsm_ctor(Fsm *me, StateHandler initial_state) {
    me->state = initial_state;
}
void Fsm_init(Fsm *me) {
    (*me->state)(me, &entryEvt);
}
void Fsm_dispatch(Fsm *me, ipc_event_t *evt) {
    StateHandler prev_state = me->state;
    sm_status_t status = (*me->state)(me, evt);
    if (status == SM_TRANS) {
        (*prev_state)(me, &exitEvt);
        (*me->state)(me, &entryEvt);
    }
}