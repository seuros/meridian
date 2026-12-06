// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Abdelkader Boudih <oss@seuros.com>

#include "widget_internal.h"

#define PANEL_BODY_TOP 5
#define PANEL_BODY_ROWS 15
#define PANEL_ACT_ROW (CONN_ROWS - 4)

typedef enum
{
    PANEL_EV_KEY_UP = 0,
    PANEL_EV_KEY_DOWN = 1,
    PANEL_EV_KEY_HOME = 2,
    PANEL_EV_KEY_END = 3,
    PANEL_EV_KEY_LEFT = 4,
    PANEL_EV_KEY_RIGHT = 5,
    PANEL_EV_KEY_ENTER = 6,
    PANEL_EV_KEY_ESCAPE = 7,
    PANEL_EV_KEY_DIGIT = 8,
} PanelSmEvent;

typedef enum
{
    PANEL_G_HAS_ACTIONS = 0,
    PANEL_G_DIGIT_VALID = 1,
} PanelSmGuard;

typedef enum
{
    PANEL_A_SCROLL = 0,
    PANEL_A_ACT_NAV = 1,
    PANEL_A_CHOOSE_ENTER = 2,
    PANEL_A_CANCEL = 3,
    PANEL_A_CHOOSE_DIGIT = 4,
} PanelSmAction;

static UINTN pn_len(const char *s)
{
    UINTN n = 0;
    if (s)
        while (s[n])
            n++;
    return n;
}

static ConnPanel *panel_from_machine(const state_machine_t *m)
{
    return (ConnPanel *)state_machine_userdata(m);
}

static bool guard_has_actions(const state_machine_t *m, state_machine_event_id_t ev,
                              const void *payload)
{
    const ConnPanel *p = (const ConnPanel *)state_machine_userdata(m);
    (void)ev;
    (void)payload;
    return p != NULL && p->act_count > 0;
}

static bool guard_digit_valid(const state_machine_t *m, state_machine_event_id_t ev,
                              const void *payload)
{
    const ConnPanel *p = (const ConnPanel *)state_machine_userdata(m);
    const ConnEvent *key = payload;
    (void)ev;
    if (p == NULL || key == NULL)
        return false;
    return key->digit >= 1 && (UINTN)key->digit <= p->act_count;
}

static void action_scroll(const state_machine_t *m, state_machine_event_id_t ev, void *payload)
{
    ConnPanel *p = panel_from_machine(m);
    (void)payload;
    if (p == NULL)
        return;
    switch (ev) {
    case PANEL_EV_KEY_UP:
        if (p->body_first > 0)
            p->body_first--;
        break;
    case PANEL_EV_KEY_DOWN:
        if (p->body_first + (UINTN)PANEL_BODY_ROWS < p->body_count)
            p->body_first++;
        break;
    case PANEL_EV_KEY_HOME:
        p->body_first = 0;
        break;
    case PANEL_EV_KEY_END:
        p->body_first =
            (p->body_count > (UINTN)PANEL_BODY_ROWS) ? p->body_count - (UINTN)PANEL_BODY_ROWS : 0;
        break;
    default:
        break;
    }
}

static void action_act_nav(const state_machine_t *m, state_machine_event_id_t ev, void *payload)
{
    ConnPanel *p = panel_from_machine(m);
    (void)payload;
    if (p == NULL)
        return;
    if (ev == PANEL_EV_KEY_LEFT) {
        if (p->selected > 0)
            p->selected--;
    }
    else {
        if (p->selected + 1 < p->act_count)
            p->selected++;
    }
}

static void action_choose_enter(const state_machine_t *m, state_machine_event_id_t ev,
                                void *payload)
{
    ConnPanel *p = panel_from_machine(m);
    (void)payload;
    (void)ev;
    if (p == NULL)
        return;
    p->status = CONN_PANEL_CHOSEN;
}

static void action_cancel(const state_machine_t *m, state_machine_event_id_t ev, void *payload)
{
    ConnPanel *p = panel_from_machine(m);
    (void)payload;
    (void)ev;
    if (p == NULL)
        return;
    p->status = CONN_PANEL_CANCELLED;
}

static void action_choose_digit(const state_machine_t *m, state_machine_event_id_t ev,
                                void *payload)
{
    ConnPanel *p = panel_from_machine(m);
    const ConnEvent *key = payload;
    (void)ev;
    if (p == NULL || key == NULL)
        return;
    p->selected = (UINTN)(key->digit - 1);
    p->status = CONN_PANEL_CHOSEN;
}

static const state_machine_guard_id_t GuardHasActions[] = {PANEL_G_HAS_ACTIONS};
static const state_machine_guard_id_t GuardDigitValid[] = {PANEL_G_DIGIT_VALID};

CONN_SM_AFTER(action_scroll)
CONN_SM_AFTER(action_act_nav)
CONN_SM_AFTER(action_choose_enter)
CONN_SM_AFTER(action_cancel)
CONN_SM_AFTER(action_choose_digit)

static const state_machine_callback_ref_t AfterRefs[] = {
    STATE_MACHINE_CB(AFTER, 0), STATE_MACHINE_CB(AFTER, 1), STATE_MACHINE_CB(AFTER, 2),
    STATE_MACHINE_CB(AFTER, 3), STATE_MACHINE_CB(AFTER, 4),
};

static const state_machine_transition_def_t ScrollTransitions[] = {
    CONN_TRANSITION_NG(ChoiceActive, 1, CHOICE_ACTIVE, AfterRefs, PANEL_A_SCROLL, 0),
};

static const state_machine_transition_def_t ActNavTransitions[] = {
    CONN_TRANSITION_NG(ChoiceActive, 1, CHOICE_ACTIVE, AfterRefs, PANEL_A_ACT_NAV, 0),
};

static const state_machine_transition_def_t EnterTransitions[] = {
    CONN_TRANSITION(ChoiceActive, 1, GuardHasActions, 1, CHOICE_CHOSEN, AfterRefs,
                    PANEL_A_CHOOSE_ENTER, 0),
    CHOICE_STAY_ACTIVE(1),
};

static const state_machine_transition_def_t EscapeTransitions[] = {
    CONN_TRANSITION_NG(ChoiceActive, 1, CHOICE_CANCELLED, AfterRefs, PANEL_A_CANCEL, 0),
};

static const state_machine_transition_def_t DigitTransitions[] = {
    CONN_TRANSITION(ChoiceActive, 1, GuardDigitValid, 1, CHOICE_CHOSEN, AfterRefs,
                    PANEL_A_CHOOSE_DIGIT, 0),
    CHOICE_STAY_ACTIVE(1),
};

static const state_machine_event_def_t PanelEvents[] = {
    CONN_SM_EVENT(PANEL_EV_KEY_UP, "key_up", ScrollTransitions),
    CONN_SM_EVENT(PANEL_EV_KEY_DOWN, "key_down", ScrollTransitions),
    CONN_SM_EVENT(PANEL_EV_KEY_HOME, "key_home", ScrollTransitions),
    CONN_SM_EVENT(PANEL_EV_KEY_END, "key_end", ScrollTransitions),
    CONN_SM_EVENT(PANEL_EV_KEY_LEFT, "key_left", ActNavTransitions),
    CONN_SM_EVENT(PANEL_EV_KEY_RIGHT, "key_right", ActNavTransitions),
    CONN_SM_EVENT(PANEL_EV_KEY_ENTER, "key_enter", EnterTransitions),
    CONN_SM_EVENT(PANEL_EV_KEY_ESCAPE, "key_escape", EscapeTransitions),
    CONN_SM_EVENT(PANEL_EV_KEY_DIGIT, "key_digit", DigitTransitions),
};

static const state_machine_guard_def_t PanelGuards[] = {
    {.fn = guard_has_actions, .name = "has_actions"},
    {.fn = guard_digit_valid, .name = "digit_valid"},
};

static const state_machine_callback_def_t PanelActions[] = {
    {.fn = action_scroll_after, .name = "scroll"},
    {.fn = action_act_nav_after, .name = "act_nav"},
    {.fn = action_choose_enter_after, .name = "choose_enter"},
    {.fn = action_cancel_after, .name = "cancel"},
    {.fn = action_choose_digit_after, .name = "choose_digit"},
};

static const state_machine_def_t ConnPanelMachine = {
    STATE_MACHINE_DEF_PREAMBLE, // NOLINT(bugprone-signed-bitwise): vendored spec version macro
    .name = "conn_panel",
    .initial = CHOICE_ACTIVE,
    CONN_SM_TABLES(ChoiceStates, PanelEvents, PanelGuards, PanelActions),
};

static state_machine_event_id_t event_for_key(ConnKey key)
{
    switch (key) {
    case CONN_KEY_UP:
        return PANEL_EV_KEY_UP;
    case CONN_KEY_DOWN:
        return PANEL_EV_KEY_DOWN;
    case CONN_KEY_HOME:
        return PANEL_EV_KEY_HOME;
    case CONN_KEY_END:
        return PANEL_EV_KEY_END;
    case CONN_KEY_LEFT:
        return PANEL_EV_KEY_LEFT;
    case CONN_KEY_RIGHT:
        return PANEL_EV_KEY_RIGHT;
    case CONN_KEY_ENTER:
        return PANEL_EV_KEY_ENTER;
    case CONN_KEY_ESCAPE:
        return PANEL_EV_KEY_ESCAPE;
    case CONN_KEY_DIGIT:
        return PANEL_EV_KEY_DIGIT;
    default:
        return STATE_MACHINE_ID_NONE;
    }
}

VOID conn_panel_init(ConnPanel *p, const char *title)
{
    char *b = (char *)p;
    UINTN i;
    for (i = 0; i < sizeof(*p); i++)
        b[i] = 0;
    conn_cp_bounded(p->title, title, sizeof p->title);
    p->status = CONN_PANEL_ACTIVE;
    if (state_machine_init(&p->machine, &ConnPanelMachine, p) != 0)
        p->status = CONN_PANEL_CANCELLED;
}

VOID conn_panel_add_body(ConnPanel *p, const char *line)
{
    if (p->body_count < CONN_PANEL_BODY)
        conn_cp_bounded(p->body[p->body_count++], line, CONN_PANEL_COLS);
}

BOOLEAN conn_panel_add_action(ConnPanel *p, const char *label)
{
    if (p->act_count >= CONN_PANEL_ACTS)
        return FALSE;
    conn_cp_bounded(p->act[p->act_count++], label, CONN_PANEL_ALBL);
    return TRUE;
}

VOID conn_panel_set_default(ConnPanel *p, UINTN idx)
{
    if (p == NULL || p->act_count == 0)
        return;
    p->selected = (idx < p->act_count) ? idx : p->act_count - 1;
}

ConnCommand conn_panel_update(ConnPanel *p, ConnEvent ev)
{
    if (p == NULL || ev.type != CONN_EVENT_KEY)
        return CONN_ACT_NONE;
    return conn_widget_dispatch(&p->machine, event_for_key(ev.key), &ev);
}

VOID conn_panel_render(ConnGrid *g, const ConnPanel *p, const ConnTextTheme *th)
{
    UINTN shown, i;
    INTN col;
    UINTN total = 0;

    conn_grid_clear(g, th);
    conn_grid_frame(g, th);

    conn_grid_puts(g, 3, 1, "MERIDIAN", th->frame, CONN_TRANSPARENT, TRUE);
    conn_grid_puts(g, 12, 1, "BOOT MANAGER \xC2\xB7 CONN", th->text, CONN_TRANSPARENT, FALSE);
    conn_grid_puts(g, 3, 3, p->title, th->hi, CONN_TRANSPARENT, TRUE);

    shown = p->body_count - p->body_first;
    if (shown > (UINTN)PANEL_BODY_ROWS)
        shown = (UINTN)PANEL_BODY_ROWS;
    for (i = 0; i < shown; i++) {
        conn_grid_puts(g, 3, PANEL_BODY_TOP + (INTN)i, p->body[p->body_first + i], th->text,
                       CONN_TRANSPARENT, FALSE);
    }
    if (p->body_first > 0)
        conn_grid_set(g, CONN_COLS - 2, PANEL_BODY_TOP, 0x2191, th->dim, CONN_TRANSPARENT, FALSE);
    if (p->body_first + (UINTN)PANEL_BODY_ROWS < p->body_count)
        conn_grid_set(g, CONN_COLS - 2, PANEL_BODY_TOP + PANEL_BODY_ROWS - 1, 0x2193, th->dim,
                      CONN_TRANSPARENT, FALSE);

    for (i = 0; i < p->act_count; i++)
        total += pn_len(p->act[i]) + 4 + (i ? 1 : 0);
    col = (INTN)((CONN_COLS > total) ? (CONN_COLS - total) / 2 : 1);
    if (col < 1)
        col = 1;
    for (i = 0; i < p->act_count; i++) {
        UINTN wlen = pn_len(p->act[i]) + 4;
        BOOLEAN sel = (i == p->selected);
        ConnColor bg = sel ? th->frame : CONN_TRANSPARENT;
        ConnColor fg = sel ? conn_contrast(th->frame) : th->text;
        INTN c;
        for (c = 0; c < (INTN)wlen; c++)
            conn_grid_set(g, col + c, PANEL_ACT_ROW, 0x20, fg, bg, sel);
        conn_grid_puts(g, col + 2, PANEL_ACT_ROW, p->act[i], fg, bg, sel);
        col += (INTN)wlen + 1;
    }

    conn_grid_puts(g, 3, CONN_ROWS - 2,
                   "\xE2\x86\x91\xE2\x86\x93 scroll   \xE2\x86\x90\xE2\x86\x92 select   ENTER "
                   "confirm   ESC cancel",
                   th->dim, CONN_TRANSPARENT, FALSE);
}
