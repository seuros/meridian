// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Abdelkader Boudih <oss@seuros.com>

#include "conn_core.h"

typedef enum
{
    CONN_UI_ST_BOOTSTRAP = 0,
    CONN_UI_ST_EMPTY = 1,
    CONN_UI_ST_AUTOBOOT = 2,
    CONN_UI_ST_MANUAL = 3,
    CONN_UI_ST_SAVER = 4,
    CONN_UI_ST_LAUNCH = 5,

} ConnUiSmState;

typedef enum
{
    CONN_UI_EV_INIT = 0,
    CONN_UI_EV_KEY_UP = 1,
    CONN_UI_EV_KEY_DOWN = 2,
    CONN_UI_EV_KEY_DIGIT = 3,
    CONN_UI_EV_KEY_ENTER = 4,
    CONN_UI_EV_KEY_OTHER = 5,
    CONN_UI_EV_TICK = 6,
    CONN_UI_EV_REMOTE = 7,
    CONN_UI_EV_KEY_PAGE_UP = 8,
    CONN_UI_EV_KEY_PAGE_DOWN = 9,
} ConnUiSmEvent;

typedef enum
{
    CONN_UI_G_LIST_EMPTY = 0,
    CONN_UI_G_LIST_AUTOBOOT = 1,
    CONN_UI_G_LIST_ENTRIES = 2,
    CONN_UI_G_TICK_LAUNCH = 3,
    CONN_UI_G_TICK_REDRAW = 4,
    CONN_UI_G_IDLE_READY = 5,
} ConnUiSmGuard;

typedef enum
{
    CONN_UI_A_INIT_EMPTY = 0,
    CONN_UI_A_INIT_AUTOBOOT = 1,
    CONN_UI_A_INIT_MANUAL = 2,
    CONN_UI_A_KEY = 3,
    CONN_UI_A_TICK_LAUNCH = 4,
    CONN_UI_A_TICK_REDRAW = 5,
    CONN_UI_A_TICK_IDLE = 6,
    CONN_UI_A_ENTER_SAVER = 7,
    CONN_UI_A_TICK_SAVER = 8,
    CONN_UI_A_WAKE = 9,
    CONN_UI_A_REMOTE = 10,
} ConnUiSmAction;

typedef struct
{
    const ConnEntryList *list;
    INTN digit;
    ConnWakeIntent wake;
    UINTN wake_index;
    ConnAction action;
} ConnUiDispatch;

static ConnUiState *ui_from_machine(const state_machine_t *m)
{
    return (ConnUiState *)state_machine_userdata(m);
}

static const ConnEntryList *list_from_payload(const void *payload)
{
    const ConnUiDispatch *ctx = (const ConnUiDispatch *)payload;
    return ctx != NULL ? ctx->list : NULL;
}

static BOOLEAN ui_tick_active(const ConnUiState *st, const ConnEntryList *list)
{
    return st != NULL && list != NULL && st->autoboot && !st->cancelled && list->count > 0;
}

static VOID ui_bump_idle(ConnUiState *st)
{
    if (st != NULL && st->idle_s < 0xFFFFFFFFu) {
        st->idle_s++;
    }
}

static VOID ui_reset_idle(ConnUiState *st)
{
    if (st != NULL) {
        st->idle_s = 0;
        st->saver_frame = 0;
    }
}

static bool guard_list_empty(const state_machine_t *m, state_machine_event_id_t event,
                             const void *payload)
{
    const ConnEntryList *list = list_from_payload(payload);
    (void)m;
    (void)event;
    return list != NULL && list->count == 0;
}

static bool guard_list_autoboot(const state_machine_t *m, state_machine_event_id_t event,
                                const void *payload)
{
    const ConnEntryList *list = list_from_payload(payload);
    (void)m;
    (void)event;
    return list != NULL && list->count > 0 && list->allow_autoboot;
}

static bool guard_list_entries(const state_machine_t *m, state_machine_event_id_t event,
                               const void *payload)
{
    const ConnEntryList *list = list_from_payload(payload);
    (void)m;
    (void)event;
    return list != NULL && list->count > 0;
}

static bool guard_tick_launch(const state_machine_t *m, state_machine_event_id_t event,
                              const void *payload)
{
    const ConnEntryList *list = list_from_payload(payload);
    const ConnUiState *st = (const ConnUiState *)state_machine_userdata(m);
    (void)event;
    return ui_tick_active(st, list) && st->countdown_s <= 1;
}

static bool guard_tick_redraw(const state_machine_t *m, state_machine_event_id_t event,
                              const void *payload)
{
    const ConnEntryList *list = list_from_payload(payload);
    const ConnUiState *st = (const ConnUiState *)state_machine_userdata(m);
    (void)event;
    return ui_tick_active(st, list) && st->countdown_s > 1;
}

static bool guard_idle_ready(const state_machine_t *m, state_machine_event_id_t event,
                             const void *payload)
{
    const ConnUiState *st = (const ConnUiState *)state_machine_userdata(m);
    (void)event;
    (void)payload;

    return st != NULL && st->screensaver_s > 0 && st->idle_s >= st->screensaver_s - 1;
}

static void init_common(ConnUiState *st, const ConnEntryList *list)
{
    st->selected = list != NULL && list->default_index < list->count ? list->default_index : 0;
    st->cancelled = FALSE;
    st->status = CONN_UI_OK;
    st->idle_s = 0;
    st->saver_frame = 0;
    st->saver_active = FALSE;
}

static void action_init_empty(const state_machine_t *m, state_machine_event_id_t event,
                              void *payload)
{
    ConnUiState *st = ui_from_machine(m);
    const ConnEntryList *list = list_from_payload(payload);
    (void)event;
    init_common(st, list);
    st->autoboot = FALSE;
    st->countdown_s = 0;
    st->status = CONN_UI_EMPTY;
}

static void action_init_autoboot(const state_machine_t *m, state_machine_event_id_t event,
                                 void *payload)
{
    ConnUiState *st = ui_from_machine(m);
    const ConnEntryList *list = list_from_payload(payload);
    (void)event;
    init_common(st, list);
    st->autoboot = TRUE;
    st->countdown_s = CONN_AUTOBOOT_SECONDS;
}

static void action_init_manual(const state_machine_t *m, state_machine_event_id_t event,
                               void *payload)
{
    ConnUiState *st = ui_from_machine(m);
    const ConnEntryList *list = list_from_payload(payload);
    (void)event;
    init_common(st, list);
    st->autoboot = FALSE;
    st->countdown_s = 0;
}

static void action_key(const state_machine_t *m, state_machine_event_id_t event, void *payload)
{
    ConnUiState *st = ui_from_machine(m);
    ConnUiDispatch *ctx = (ConnUiDispatch *)payload;
    const ConnEntryList *list = ctx != NULL ? ctx->list : NULL;
    BOOLEAN was_running;

    if (st == NULL || ctx == NULL) {
        return;
    }
    ui_reset_idle(st);
    st->saver_active = FALSE;
    if (list == NULL || list->count == 0) {
        return;
    }

    was_running = st->autoboot;
    st->autoboot = FALSE;
    st->cancelled = TRUE;
    st->status = CONN_UI_OK;

    switch (event) {
    case CONN_UI_EV_KEY_UP:
        if (st->selected > 0) {
            st->selected--;
        }
        ctx->action = CONN_ACT_REDRAW;
        break;
    case CONN_UI_EV_KEY_DOWN:
        if (st->selected + 1 < list->count) {
            st->selected++;
        }
        ctx->action = CONN_ACT_REDRAW;
        break;
    case CONN_UI_EV_KEY_PAGE_UP:
        st->selected = conn_page_step(st->selected, list->count, CONN_MENU_PAGE_ROWS, FALSE);
        ctx->action = CONN_ACT_REDRAW;
        break;
    case CONN_UI_EV_KEY_PAGE_DOWN:
        st->selected = conn_page_step(st->selected, list->count, CONN_MENU_PAGE_ROWS, TRUE);
        ctx->action = CONN_ACT_REDRAW;
        break;
    case CONN_UI_EV_KEY_DIGIT:
        if (ctx->digit >= 1 && (UINTN)ctx->digit <= list->count) {
            st->selected = (UINTN)(ctx->digit - 1);
        }
        ctx->action = CONN_ACT_REDRAW;
        break;
    case CONN_UI_EV_KEY_ENTER:
        ctx->action = CONN_ACT_LAUNCH;
        break;
    default:
        ctx->action = was_running ? CONN_ACT_REDRAW : CONN_ACT_NONE;
        break;
    }
}

static void action_wake(const state_machine_t *m, state_machine_event_id_t event, void *payload)
{
    ConnUiState *st = ui_from_machine(m);
    ConnUiDispatch *ctx = (ConnUiDispatch *)payload;
    const ConnEntryList *list = ctx != NULL ? ctx->list : NULL;
    (void)event;

    if (st == NULL || ctx == NULL) {
        return;
    }

    ui_reset_idle(st);
    st->saver_active = FALSE;
    st->autoboot = FALSE;
    st->cancelled = TRUE;
    st->status = (list != NULL && list->count == 0) ? CONN_UI_EMPTY : CONN_UI_OK;
    ctx->action = CONN_ACT_REDRAW;
}

static void action_remote(const state_machine_t *m, state_machine_event_id_t event, void *payload)
{
    ConnUiState *st = ui_from_machine(m);
    ConnUiDispatch *ctx = (ConnUiDispatch *)payload;
    const ConnEntryList *list = ctx != NULL ? ctx->list : NULL;
    (void)event;

    if (st == NULL || ctx == NULL) {
        return;
    }

    ui_reset_idle(st);
    st->saver_active = FALSE;
    st->autoboot = FALSE;
    st->cancelled = TRUE;
    st->status = (list != NULL && list->count == 0) ? CONN_UI_EMPTY : CONN_UI_OK;

    if (ctx->wake == CONN_WAKE_SELECT || ctx->wake == CONN_WAKE_LAUNCH) {
        if (list == NULL || ctx->wake_index >= list->count) {
            ctx->action = CONN_ACT_REDRAW;
            return;
        }
        st->selected = ctx->wake_index;
        ctx->action = (ctx->wake == CONN_WAKE_LAUNCH) ? CONN_ACT_LAUNCH : CONN_ACT_REDRAW;
        return;
    }

    ctx->action = CONN_ACT_REDRAW;
}

static void action_tick_launch(const state_machine_t *m, state_machine_event_id_t event,
                               void *payload)
{
    ConnUiState *st = ui_from_machine(m);
    ConnUiDispatch *ctx = (ConnUiDispatch *)payload;
    const ConnEntryList *list = ctx != NULL ? ctx->list : NULL;
    (void)event;

    if (st == NULL || ctx == NULL || list == NULL) {
        return;
    }

    st->countdown_s = 0;
    st->autoboot = FALSE;
    st->saver_active = FALSE;
    st->selected = list->default_index < list->count ? list->default_index : 0;
    ctx->action = CONN_ACT_LAUNCH;
}

static void action_tick_redraw(const state_machine_t *m, state_machine_event_id_t event,
                               void *payload)
{
    ConnUiState *st = ui_from_machine(m);
    ConnUiDispatch *ctx = (ConnUiDispatch *)payload;
    (void)event;

    if (st == NULL || ctx == NULL) {
        return;
    }
    if (st->countdown_s > 0) {
        st->countdown_s--;
    }
    ctx->action = CONN_ACT_REDRAW;
}

static void action_tick_idle(const state_machine_t *m, state_machine_event_id_t event,
                             void *payload)
{
    ConnUiState *st = ui_from_machine(m);
    (void)event;
    (void)payload;

    ui_bump_idle(st);
}

static void action_enter_saver(const state_machine_t *m, state_machine_event_id_t event,
                               void *payload)
{
    ConnUiState *st = ui_from_machine(m);
    ConnUiDispatch *ctx = (ConnUiDispatch *)payload;
    (void)event;

    if (st == NULL || ctx == NULL) {
        return;
    }
    ui_bump_idle(st);
    st->saver_frame = 0;
    st->saver_active = TRUE;
    st->autoboot = FALSE;
    ctx->action = CONN_ACT_REDRAW;
}

static void action_tick_saver(const state_machine_t *m, state_machine_event_id_t event,
                              void *payload)
{
    ConnUiState *st = ui_from_machine(m);
    ConnUiDispatch *ctx = (ConnUiDispatch *)payload;
    (void)event;

    if (st == NULL || ctx == NULL) {
        return;
    }
    ui_bump_idle(st);
    st->saver_active = TRUE;
    if (st->saver_frame < 0xFFFFFFFFu) {
        st->saver_frame++;
    }
    ctx->action = CONN_ACT_REDRAW;
}

static const state_machine_state_def_t ConnUiStates[] = {
    CONN_SM_STATE(CONN_UI_ST_BOOTSTRAP, "bootstrap"), CONN_SM_STATE(CONN_UI_ST_EMPTY, "empty"),
    CONN_SM_STATE(CONN_UI_ST_AUTOBOOT, "autoboot"),   CONN_SM_STATE(CONN_UI_ST_MANUAL, "manual"),
    CONN_SM_STATE(CONN_UI_ST_SAVER, "saver"),         CONN_SM_STATE(CONN_UI_ST_LAUNCH, "launching"),
};

static const state_machine_state_id_t SrcBootstrap[] = {
    CONN_UI_ST_BOOTSTRAP,
};
static const state_machine_state_id_t SrcEmpty[] = {
    CONN_UI_ST_EMPTY,
};
static const state_machine_state_id_t SrcManual[] = {
    CONN_UI_ST_MANUAL,
};
static const state_machine_state_id_t SrcSaver[] = {
    CONN_UI_ST_SAVER,
};
static const state_machine_state_id_t SrcInteractive[] = {
    CONN_UI_ST_AUTOBOOT,
    CONN_UI_ST_MANUAL,
};
static const state_machine_state_id_t SrcAutoboot[] = {
    CONN_UI_ST_AUTOBOOT,
};
static const state_machine_state_id_t SrcRemote[] = {
    CONN_UI_ST_EMPTY,
    CONN_UI_ST_AUTOBOOT,
    CONN_UI_ST_MANUAL,
    CONN_UI_ST_SAVER,
};

static const state_machine_guard_id_t GuardListEmpty[] = {
    CONN_UI_G_LIST_EMPTY,
};
static const state_machine_guard_id_t GuardListAutoboot[] = {
    CONN_UI_G_LIST_AUTOBOOT,
};
static const state_machine_guard_id_t GuardListEntries[] = {
    CONN_UI_G_LIST_ENTRIES,
};
static const state_machine_guard_id_t GuardTickLaunch[] = {
    CONN_UI_G_TICK_LAUNCH,
};
static const state_machine_guard_id_t GuardTickRedraw[] = {
    CONN_UI_G_TICK_REDRAW,
};
static const state_machine_guard_id_t GuardIdleReady[] = {
    CONN_UI_G_IDLE_READY,
};

CONN_SM_AFTER(action_init_empty)
CONN_SM_AFTER(action_init_autoboot)
CONN_SM_AFTER(action_init_manual)
CONN_SM_AFTER(action_key)
CONN_SM_AFTER(action_wake)
CONN_SM_AFTER(action_remote)
CONN_SM_AFTER(action_tick_launch)
CONN_SM_AFTER(action_tick_redraw)
CONN_SM_AFTER(action_tick_idle)
CONN_SM_AFTER(action_enter_saver)
CONN_SM_AFTER(action_tick_saver)

static const state_machine_callback_ref_t AfterRefs[] = {
    STATE_MACHINE_CB(AFTER, 0), STATE_MACHINE_CB(AFTER, 1),  STATE_MACHINE_CB(AFTER, 2),
    STATE_MACHINE_CB(AFTER, 3), STATE_MACHINE_CB(AFTER, 4),  STATE_MACHINE_CB(AFTER, 5),
    STATE_MACHINE_CB(AFTER, 6), STATE_MACHINE_CB(AFTER, 7),  STATE_MACHINE_CB(AFTER, 8),
    STATE_MACHINE_CB(AFTER, 9), STATE_MACHINE_CB(AFTER, 10),
};

static const state_machine_transition_def_t InitTransitions[] = {
    CONN_TRANSITION(SrcBootstrap, 1, GuardListEmpty, 1, CONN_UI_ST_EMPTY, AfterRefs,
                    CONN_UI_A_INIT_EMPTY, 0),
    CONN_TRANSITION(SrcBootstrap, 1, GuardListAutoboot, 1, CONN_UI_ST_AUTOBOOT, AfterRefs,
                    CONN_UI_A_INIT_AUTOBOOT, 1),
    CONN_TRANSITION(SrcBootstrap, 1, GuardListEntries, 1, CONN_UI_ST_MANUAL, AfterRefs,
                    CONN_UI_A_INIT_MANUAL, 2),
};

static const state_machine_transition_def_t KeyTransition[] = {
    CONN_TRANSITION_NG(SrcInteractive, 2, CONN_UI_ST_MANUAL, AfterRefs, CONN_UI_A_KEY, 0),
    CONN_TRANSITION_NG(SrcSaver, 1, CONN_UI_ST_MANUAL, AfterRefs, CONN_UI_A_WAKE, 1),
};

static const state_machine_transition_def_t TickTransitions[] = {
    CONN_TRANSITION(SrcAutoboot, 1, GuardTickLaunch, 1, CONN_UI_ST_LAUNCH, AfterRefs,
                    CONN_UI_A_TICK_LAUNCH, 0),
    CONN_TRANSITION(SrcAutoboot, 1, GuardTickRedraw, 1, CONN_UI_ST_AUTOBOOT, AfterRefs,
                    CONN_UI_A_TICK_REDRAW, 1),
    CONN_TRANSITION(SrcManual, 1, GuardIdleReady, 1, CONN_UI_ST_SAVER, AfterRefs,
                    CONN_UI_A_ENTER_SAVER, 2),
    CONN_TRANSITION(SrcEmpty, 1, GuardIdleReady, 1, CONN_UI_ST_SAVER, AfterRefs,
                    CONN_UI_A_ENTER_SAVER, 3),
    CONN_TRANSITION_NG(SrcSaver, 1, CONN_UI_ST_SAVER, AfterRefs, CONN_UI_A_TICK_SAVER, 4),
    CONN_TRANSITION_NG(SrcManual, 1, CONN_UI_ST_MANUAL, AfterRefs, CONN_UI_A_TICK_IDLE, 5),
    CONN_TRANSITION_NG(SrcEmpty, 1, CONN_UI_ST_EMPTY, AfterRefs, CONN_UI_A_TICK_IDLE, 6),
};

static const state_machine_transition_def_t RemoteTransition[] = {
    CONN_TRANSITION_NG(SrcRemote, 4, CONN_UI_ST_MANUAL, AfterRefs, CONN_UI_A_REMOTE, 0),
};

static const state_machine_event_def_t ConnUiEvents[] = {
    CONN_SM_EVENT(CONN_UI_EV_INIT, "init", InitTransitions),
    CONN_SM_EVENT(CONN_UI_EV_KEY_UP, "key_up", KeyTransition),
    CONN_SM_EVENT(CONN_UI_EV_KEY_DOWN, "key_down", KeyTransition),
    CONN_SM_EVENT(CONN_UI_EV_KEY_DIGIT, "key_digit", KeyTransition),
    CONN_SM_EVENT(CONN_UI_EV_KEY_ENTER, "key_enter", KeyTransition),
    CONN_SM_EVENT(CONN_UI_EV_KEY_OTHER, "key_other", KeyTransition),
    CONN_SM_EVENT(CONN_UI_EV_TICK, "tick", TickTransitions),
    CONN_SM_EVENT(CONN_UI_EV_REMOTE, "remote", RemoteTransition),
    CONN_SM_EVENT(CONN_UI_EV_KEY_PAGE_UP, "key_page_up", KeyTransition),
    CONN_SM_EVENT(CONN_UI_EV_KEY_PAGE_DOWN, "key_page_down", KeyTransition),
};

static const state_machine_guard_def_t ConnUiGuards[] = {
    {.fn = guard_list_empty, .name = "list_empty"},
    {.fn = guard_list_autoboot, .name = "list_autoboot"},
    {.fn = guard_list_entries, .name = "list_entries"},
    {.fn = guard_tick_launch, .name = "tick_launch"},
    {.fn = guard_tick_redraw, .name = "tick_redraw"},
    {.fn = guard_idle_ready, .name = "idle_ready"},
};

static const state_machine_callback_def_t ConnUiActions[] = {
    {.fn = action_init_empty_after, .name = "init_empty"},
    {.fn = action_init_autoboot_after, .name = "init_autoboot"},
    {.fn = action_init_manual_after, .name = "init_manual"},
    {.fn = action_key_after, .name = "key"},
    {.fn = action_tick_launch_after, .name = "tick_launch"},
    {.fn = action_tick_redraw_after, .name = "tick_redraw"},
    {.fn = action_tick_idle_after, .name = "tick_idle"},
    {.fn = action_enter_saver_after, .name = "enter_saver"},
    {.fn = action_tick_saver_after, .name = "tick_saver"},
    {.fn = action_wake_after, .name = "wake"},
    {.fn = action_remote_after, .name = "remote"},
};

static const state_machine_def_t ConnUiMachine = {
    STATE_MACHINE_DEF_PREAMBLE, // NOLINT(bugprone-signed-bitwise): vendored spec version macro
    .name = "conn_ui",
    .initial = CONN_UI_ST_BOOTSTRAP,
    CONN_SM_TABLES(ConnUiStates, ConnUiEvents, ConnUiGuards, ConnUiActions),
};

static state_machine_event_id_t event_for_key(ConnKey key)
{
    switch (key) {
    case CONN_KEY_UP:
        return CONN_UI_EV_KEY_UP;
    case CONN_KEY_DOWN:
        return CONN_UI_EV_KEY_DOWN;
    case CONN_KEY_PAGE_UP:
        return CONN_UI_EV_KEY_PAGE_UP;
    case CONN_KEY_PAGE_DOWN:
        return CONN_UI_EV_KEY_PAGE_DOWN;
    case CONN_KEY_DIGIT:
        return CONN_UI_EV_KEY_DIGIT;
    case CONN_KEY_ENTER:
        return CONN_UI_EV_KEY_ENTER;
    default:
        return CONN_UI_EV_KEY_OTHER;
    }
}

VOID conn_ui_init(ConnUiState *st, const ConnEntryList *list)
{
    ConnUiDispatch ctx = {list, 0, CONN_WAKE_DISMISS, 0, CONN_ACT_NONE};

    st->selected = 0;
    st->countdown_s = 0;
    st->idle_s = 0;
    st->saver_frame = 0;
    st->screensaver_s = 0;
    st->saver_active = FALSE;
    st->autoboot = FALSE;
    st->cancelled = FALSE;
    st->status = CONN_UI_EMPTY;

    if (state_machine_init(&st->machine, &ConnUiMachine, st) != 0) {
        return;
    }
    (void)state_machine_dispatch(&st->machine, CONN_UI_EV_INIT, &ctx);
}

ConnAction conn_ui_on_key(ConnUiState *st, ConnKey key, INTN digit, const ConnEntryList *list)
{
    ConnUiDispatch ctx = {list, digit, CONN_WAKE_DISMISS, 0, CONN_ACT_NONE};
    (void)state_machine_dispatch(&st->machine, event_for_key(key), &ctx);
    return ctx.action;
}

ConnAction conn_ui_on_tick(ConnUiState *st, const ConnEntryList *list)
{
    ConnUiDispatch ctx = {list, 0, CONN_WAKE_DISMISS, 0, CONN_ACT_NONE};
    (void)state_machine_dispatch(&st->machine, CONN_UI_EV_TICK, &ctx);
    return ctx.action;
}

ConnAction conn_ui_on_remote(ConnUiState *st, ConnWakeIntent wake, UINTN wake_index,
                             const ConnEntryList *list)
{
    ConnUiDispatch ctx = {list, 0, wake, wake_index, CONN_ACT_NONE};
    (void)state_machine_dispatch(&st->machine, CONN_UI_EV_REMOTE, &ctx);
    return ctx.action;
}

VOID conn_ui_set_screensaver(ConnUiState *st, UINT32 seconds)
{
    if (st != NULL) {
        st->screensaver_s = seconds;
        if (seconds == 0) {
            st->idle_s = 0;
            st->saver_frame = 0;
        }
    }
}
