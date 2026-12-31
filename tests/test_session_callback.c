// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// The session state callback may use the session functions

#include <stdio.h>
#include <string.h>
#include "eni/session.h"

static int failures = 0;

static void expect(int ok, const char *what)
{
    printf("[%s] %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok) failures++;
}

/* Results are printed line by line, so a hang shows which case it is in. */
static void begin(const char *name)
{
    printf("%s\n", name);
    fflush(stdout);
}

typedef struct {
    eni_session_t       session;
    eni_session_state_t seen[8];
    int                 calls;
} app_t;

static app_t app;

static void record(app_t *a, eni_session_state_t new_state)
{
    if (a->calls < 8) a->seen[a->calls] = new_state;
    a->calls++;
}

static void note_pause(eni_session_state_t old_state, eni_session_state_t new_state, void *data)
{
    app_t *a = (app_t *)data;
    (void)old_state;
    record(a, new_state);
    if (new_state == ENI_SESSION_PAUSED)
        eni_session_set_meta(&a->session, "paused", "yes");
}

static void stop_on_pause(eni_session_state_t old_state, eni_session_state_t new_state, void *data)
{
    app_t *a = (app_t *)data;
    (void)old_state;
    record(a, new_state);
    if (new_state == ENI_SESSION_PAUSED)
        eni_session_stop(&a->session);
}

static void test_callback_stores_metadata(void)
{
    begin("a callback stores metadata when the session pauses");
    memset(&app, 0, sizeof(app));
    eni_session_init(&app.session);
    eni_session_set_callback(&app.session, note_pause, &app);
    eni_session_start(&app.session);
    expect(eni_session_pause(&app.session) == ENI_OK, "pause returns");
    const char *value = eni_session_get_meta(&app.session, "paused");
    expect(value && strcmp(value, "yes") == 0, "the metadata is stored");
    expect(eni_session_resume(&app.session) == ENI_OK, "the session can be resumed");
    eni_session_destroy(&app.session);
}

static void test_callback_changes_state(void)
{
    begin("a callback stops the session when it pauses");
    memset(&app, 0, sizeof(app));
    eni_session_init(&app.session);
    eni_session_set_callback(&app.session, stop_on_pause, &app);
    eni_session_start(&app.session);
    expect(eni_session_pause(&app.session) == ENI_OK, "pause returns");
    expect(eni_session_get_state(&app.session) == ENI_SESSION_STOPPED, "the session is stopped");
    expect(app.calls == 3 && app.seen[0] == ENI_SESSION_RUNNING &&
           app.seen[1] == ENI_SESSION_PAUSED && app.seen[2] == ENI_SESSION_STOPPED,
           "the callback saw running, paused, stopped");
    eni_session_destroy(&app.session);
}

int main(void)
{
    test_callback_stores_metadata();
    test_callback_changes_state();
    printf("%d failed\n", failures);
    return failures == 0 ? 0 : 1;
}
