// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Abdelkader Boudih <oss@seuros.com>

#ifndef CONN_WIDGET_INTERNAL_H
#define CONN_WIDGET_INTERNAL_H

#include "conn_core.h"

enum
{
    CHOICE_ACTIVE,
    CHOICE_CHOSEN,
    CHOICE_CANCELLED,
};

static const state_machine_state_def_t ChoiceStates[] = {
    CONN_SM_STATE(CHOICE_ACTIVE, "active"),
    CONN_SM_STATE(CHOICE_CHOSEN, "chosen"),
    CONN_SM_STATE(CHOICE_CANCELLED, "cancelled"),
};

static const state_machine_state_id_t ChoiceActive[] = {CHOICE_ACTIVE};

// Unguarded, actionless fallback after a choice guard fails.
#define CHOICE_STAY_ACTIVE(ord)                                                                    \
    {.sources = ChoiceActive,                                                                      \
     .source_count = ARRAY_SIZE(ChoiceActive),                                                     \
     .target = CHOICE_ACTIVE,                                                                      \
     .ordinal = (ord)}

// Modal widgets redraw on every accepted transition, even when a guard
// selects a no-op fallback. Unmapped keys and events after dismissal do not.
static inline ConnCommand conn_widget_dispatch(state_machine_t *m, state_machine_event_id_t id,
                                               ConnEvent *event)
{
    if (id == STATE_MACHINE_ID_NONE)
        return CONN_ACT_NONE;
    return state_machine_dispatch(m, id, event) == 0 ? CONN_ACT_REDRAW : CONN_ACT_NONE;
}

#endif
