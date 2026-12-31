// Minimal test to isolate session/calibration crash
#include <stdio.h>
#include <string.h>
#include "eni/session.h"
#include "eni/calibration.h"
#include "eni/profile.h"
#include "eni/transfer.h"
#include "eni/config.h"
#include "eni/log.h"
#include "eni_platform/platform.h"

static eni_session_t sess;
static eni_calibration_t cal;
static eni_profile_t prof;

/* ---- session.c checks: metadata bounds, state machine, error paths ---- */

static int s_checks_failed = 0;
#define CHECK(cond) do { if (!(cond)) { s_checks_failed++; \
    printf("[FAIL] %s:%d: %s\n", __FILE__, __LINE__, #cond); fflush(stdout); } } while (0)

static void report(const char *name, int failed_before)
{
    printf("[%s] %s\n", s_checks_failed == failed_before ? "PASS" : "FAIL", name);
    fflush(stdout);
}

static void check_ids_and_initial_state(void)
{
    int f0 = s_checks_failed;
    eni_session_t a, b;
    CHECK(eni_session_init(&a) == ENI_OK);
    CHECK(eni_session_init(&b) == ENI_OK);
    CHECK(b.id == a.id + 1);
    CHECK(eni_session_get_state(&a) == ENI_SESSION_IDLE);
    CHECK(eni_session_elapsed_ms(&a) == 0);
    CHECK(a.meta_count == 0);
    CHECK(a.subject_id[0] == '\0' && a.description[0] == '\0');
    CHECK(eni_session_get_meta(&a, "anything") == NULL);
    eni_session_destroy(&a);
    eni_session_destroy(&b);
    report("ids_and_initial_state", f0);
}

static void check_null_and_uninitialised(void)
{
    int f0 = s_checks_failed;
    eni_session_t s;
    memset(&s, 0, sizeof(s));              /* never initialised */
    CHECK(eni_session_init(NULL) == ENI_ERR_INVALID);

    CHECK(eni_session_set_subject(NULL, "x") == ENI_ERR_INVALID);
    CHECK(eni_session_set_subject(&s, "x") == ENI_ERR_INVALID);
    CHECK(eni_session_set_description(NULL, "x") == ENI_ERR_INVALID);
    CHECK(eni_session_set_description(&s, "x") == ENI_ERR_INVALID);
    CHECK(eni_session_set_meta(NULL, "k", "v") == ENI_ERR_INVALID);
    CHECK(eni_session_set_meta(&s, "k", "v") == ENI_ERR_INVALID);
    CHECK(eni_session_set_callback(NULL, NULL, NULL) == ENI_ERR_INVALID);
    CHECK(eni_session_set_callback(&s, NULL, NULL) == ENI_ERR_INVALID);
    CHECK(eni_session_start_calibration(NULL) == ENI_ERR_INVALID);
    CHECK(eni_session_start_calibration(&s) == ENI_ERR_INVALID);
    CHECK(eni_session_start(NULL) == ENI_ERR_INVALID);
    CHECK(eni_session_start(&s) == ENI_ERR_INVALID);
    CHECK(eni_session_pause(NULL) == ENI_ERR_INVALID);
    CHECK(eni_session_pause(&s) == ENI_ERR_INVALID);
    CHECK(eni_session_resume(NULL) == ENI_ERR_INVALID);
    CHECK(eni_session_resume(&s) == ENI_ERR_INVALID);
    CHECK(eni_session_stop(NULL) == ENI_ERR_INVALID);
    CHECK(eni_session_stop(&s) == ENI_ERR_INVALID);
    CHECK(s.state == ENI_SESSION_IDLE && s.meta_count == 0);

    CHECK(eni_session_get_state(NULL) == ENI_SESSION_IDLE);
    CHECK(eni_session_elapsed_ms(NULL) == 0);
    CHECK(eni_session_get_meta(NULL, "k") == NULL);
    eni_session_destroy(NULL);             /* must not crash */
    eni_session_destroy(&s);               /* uninitialised: no-op */

    /* NULL arguments on an initialised session */
    eni_session_t t;
    CHECK(eni_session_init(&t) == ENI_OK);
    CHECK(eni_session_set_subject(&t, NULL) == ENI_ERR_INVALID);
    CHECK(eni_session_set_description(&t, NULL) == ENI_ERR_INVALID);
    CHECK(eni_session_set_meta(&t, NULL, "v") == ENI_ERR_INVALID);
    CHECK(eni_session_set_meta(&t, "k", NULL) == ENI_ERR_INVALID);
    CHECK(t.meta_count == 0);
    CHECK(eni_session_get_meta(&t, NULL) == NULL);

    /* destroyed: refused like an uninitialised session; second destroy safe */
    eni_session_destroy(&t);
    CHECK(eni_session_set_meta(&t, "k", "v") == ENI_ERR_INVALID);
    CHECK(eni_session_start(&t) == ENI_ERR_INVALID);
    eni_session_destroy(&t);
    report("null_and_uninitialised", f0);
}

static void check_subject_description_truncation(void)
{
    int f0 = s_checks_failed;
    eni_session_t s;
    char longs[400];
    CHECK(eni_session_init(&s) == ENI_OK);

    memset(longs, 'S', sizeof(longs) - 1);
    longs[sizeof(longs) - 1] = '\0';
    CHECK(eni_session_set_subject(&s, longs) == ENI_OK);
    CHECK(strlen(s.subject_id) == sizeof(s.subject_id) - 1);
    CHECK(eni_session_set_description(&s, longs) == ENI_OK);
    CHECK(strlen(s.description) == sizeof(s.description) - 1);

    /* a shorter value replaces the longer one completely */
    CHECK(eni_session_set_subject(&s, "s-02") == ENI_OK);
    CHECK(strcmp(s.subject_id, "s-02") == 0);
    CHECK(eni_session_set_description(&s, "") == ENI_OK);
    CHECK(s.description[0] == '\0');
    eni_session_destroy(&s);
    report("subject_description_truncation", f0);
}

static void check_meta_capacity(void)
{
    int f0 = s_checks_failed;
    eni_session_t s;
    char key[16], val[16];
    CHECK(eni_session_init(&s) == ENI_OK);
    for (int i = 0; i < ENI_SESSION_MAX_META; i++) {
        snprintf(key, sizeof(key), "k%02d", i);
        snprintf(val, sizeof(val), "v%02d", i);
        CHECK(eni_session_set_meta(&s, key, val) == ENI_OK);
    }
    CHECK(s.meta_count == ENI_SESSION_MAX_META);

    /* one more distinct key does not fit */
    CHECK(eni_session_set_meta(&s, "extra", "x") == ENI_ERR_OVERFLOW);
    CHECK(s.meta_count == ENI_SESSION_MAX_META);
    CHECK(eni_session_get_meta(&s, "extra") == NULL);

    /* an existing key can still be updated when full */
    CHECK(eni_session_set_meta(&s, "k31", "updated") == ENI_OK);
    CHECK(s.meta_count == ENI_SESSION_MAX_META);

    for (int i = 0; i < ENI_SESSION_MAX_META - 1; i++) {
        snprintf(key, sizeof(key), "k%02d", i);
        snprintf(val, sizeof(val), "v%02d", i);
        const char *got = eni_session_get_meta(&s, key);
        CHECK(got != NULL && strcmp(got, val) == 0);
    }
    const char *last = eni_session_get_meta(&s, "k31");
    CHECK(last != NULL && strcmp(last, "updated") == 0);
    eni_session_destroy(&s);
    report("meta_capacity", f0);
}

static void check_meta_values(void)
{
    int f0 = s_checks_failed;
    eni_session_t s;
    char longv[400];
    CHECK(eni_session_init(&s) == ENI_OK);

    memset(longv, 'V', sizeof(longv) - 1);
    longv[sizeof(longv) - 1] = '\0';
    CHECK(eni_session_set_meta(&s, "long", longv) == ENI_OK);
    const char *got = eni_session_get_meta(&s, "long");
    CHECK(got != NULL && strlen(got) == sizeof(s.metadata[0].value) - 1);

    /* a shorter value replaces the old one, with no leftover tail */
    CHECK(eni_session_set_meta(&s, "long", "short") == ENI_OK);
    got = eni_session_get_meta(&s, "long");
    CHECK(got != NULL && strcmp(got, "short") == 0);
    CHECK(s.meta_count == 1);

    /* keys are case-sensitive and matched whole */
    CHECK(eni_session_set_meta(&s, "Rate", "250") == ENI_OK);
    CHECK(eni_session_get_meta(&s, "rate") == NULL);
    CHECK(eni_session_get_meta(&s, "Rat") == NULL);
    CHECK(s.meta_count == 2);

    /* empty value is stored and found */
    CHECK(eni_session_set_meta(&s, "empty", "") == ENI_OK);
    got = eni_session_get_meta(&s, "empty");
    CHECK(got != NULL && got[0] == '\0');
    eni_session_destroy(&s);
    report("meta_values", f0);
}

typedef struct {
    eni_session_state_t old_s[16], new_s[16];
    int calls;
    void *data_seen;
} cb_log_t;

static void record_cb(eni_session_state_t old_state, eni_session_state_t new_state, void *data)
{
    cb_log_t *log = (cb_log_t *)data;
    if (log->calls < 16) {
        log->old_s[log->calls] = old_state;
        log->new_s[log->calls] = new_state;
    }
    log->calls++;
    log->data_seen = data;
}

static void check_state_machine(void)
{
    int f0 = s_checks_failed;
    eni_session_t s;
    cb_log_t log;
    memset(&log, 0, sizeof(log));
    CHECK(eni_session_init(&s) == ENI_OK);
    CHECK(eni_session_set_callback(&s, record_cb, &log) == ENI_OK);

    /* IDLE: cannot pause or resume */
    CHECK(eni_session_pause(&s) == ENI_ERR_RUNTIME);
    CHECK(eni_session_resume(&s) == ENI_ERR_RUNTIME);
    CHECK(eni_session_start_calibration(&s) == ENI_OK);          /* -> CALIBRATING */

    /* CALIBRATING: no second calibration, no pause/resume */
    CHECK(eni_session_start_calibration(&s) == ENI_ERR_RUNTIME);
    CHECK(eni_session_pause(&s) == ENI_ERR_RUNTIME);
    CHECK(eni_session_resume(&s) == ENI_ERR_RUNTIME);
    CHECK(eni_session_get_state(&s) == ENI_SESSION_CALIBRATING);
    CHECK(eni_session_start(&s) == ENI_OK);                      /* -> RUNNING */

    /* RUNNING: no start, calibration or resume */
    CHECK(eni_session_start(&s) == ENI_ERR_RUNTIME);
    CHECK(eni_session_start_calibration(&s) == ENI_ERR_RUNTIME);
    CHECK(eni_session_resume(&s) == ENI_ERR_RUNTIME);
    CHECK(eni_session_pause(&s) == ENI_OK);                      /* -> PAUSED */

    /* PAUSED: no pause, start or calibration */
    CHECK(eni_session_pause(&s) == ENI_ERR_RUNTIME);
    CHECK(eni_session_start(&s) == ENI_ERR_RUNTIME);
    CHECK(eni_session_start_calibration(&s) == ENI_ERR_RUNTIME);
    CHECK(eni_session_get_state(&s) == ENI_SESSION_PAUSED);
    CHECK(eni_session_stop(&s) == ENI_OK);                       /* -> STOPPED */

    /* STOPPED: nothing restarts it */
    CHECK(eni_session_start(&s) == ENI_ERR_RUNTIME);
    CHECK(eni_session_start_calibration(&s) == ENI_ERR_RUNTIME);
    CHECK(eni_session_pause(&s) == ENI_ERR_RUNTIME);
    CHECK(eni_session_resume(&s) == ENI_ERR_RUNTIME);
    CHECK(eni_session_get_state(&s) == ENI_SESSION_STOPPED);

    /* the callback saw exactly the four successful transitions */
    CHECK(log.calls == 4);
    CHECK(log.data_seen == &log);
    CHECK(log.old_s[0] == ENI_SESSION_IDLE        && log.new_s[0] == ENI_SESSION_CALIBRATING);
    CHECK(log.old_s[1] == ENI_SESSION_CALIBRATING && log.new_s[1] == ENI_SESSION_RUNNING);
    CHECK(log.old_s[2] == ENI_SESSION_RUNNING     && log.new_s[2] == ENI_SESSION_PAUSED);
    CHECK(log.old_s[3] == ENI_SESSION_PAUSED      && log.new_s[3] == ENI_SESSION_STOPPED);
    eni_session_destroy(&s);
    report("state_machine", f0);
}

static void check_direct_start_stop_and_callback_removal(void)
{
    int f0 = s_checks_failed;
    eni_session_t s;
    cb_log_t log;
    memset(&log, 0, sizeof(log));

    /* IDLE -> RUNNING without calibration, then resume after a pause */
    CHECK(eni_session_init(&s) == ENI_OK);
    CHECK(eni_session_set_callback(&s, record_cb, &log) == ENI_OK);
    CHECK(eni_session_start(&s) == ENI_OK);
    CHECK(eni_session_get_state(&s) == ENI_SESSION_RUNNING);
    CHECK(eni_session_pause(&s) == ENI_OK);
    CHECK(eni_session_resume(&s) == ENI_OK);
    CHECK(eni_session_get_state(&s) == ENI_SESSION_RUNNING);
    CHECK(log.calls == 3);
    CHECK(log.old_s[2] == ENI_SESSION_PAUSED && log.new_s[2] == ENI_SESSION_RUNNING);

    /* with the callback cleared, transitions still happen silently */
    CHECK(eni_session_set_callback(&s, NULL, NULL) == ENI_OK);
    CHECK(eni_session_stop(&s) == ENI_OK);
    CHECK(eni_session_get_state(&s) == ENI_SESSION_STOPPED);
    CHECK(log.calls == 3);
    eni_session_destroy(&s);

    /* IDLE -> STOPPED directly: allowed, no time counted */
    CHECK(eni_session_init(&s) == ENI_OK);
    CHECK(eni_session_stop(&s) == ENI_OK);
    CHECK(eni_session_get_state(&s) == ENI_SESSION_STOPPED);
    CHECK(eni_session_elapsed_ms(&s) == 0);
    CHECK(eni_session_start(&s) == ENI_ERR_RUNTIME);
    eni_session_destroy(&s);
    report("direct_start_stop_and_callback_removal", f0);
}

static void check_elapsed_frozen_while_paused(void)
{
    int f0 = s_checks_failed;
    eni_session_t s;
    CHECK(eni_session_init(&s) == ENI_OK);
    CHECK(eni_session_start(&s) == ENI_OK);
    CHECK(eni_session_pause(&s) == ENI_OK);
    uint64_t paused = eni_session_elapsed_ms(&s);
    CHECK(paused == s.elapsed_ms);          /* no running share while paused */
    eni_platform_sleep_ms(20);
    CHECK(eni_session_elapsed_ms(&s) == paused);
    CHECK(eni_session_stop(&s) == ENI_OK);  /* stop from PAUSED adds nothing */
    CHECK(eni_session_elapsed_ms(&s) == paused);
    eni_platform_sleep_ms(20);
    CHECK(eni_session_elapsed_ms(&s) == paused);
    eni_session_destroy(&s);
    report("elapsed_frozen_while_paused", f0);
}

int main(void)
{
    printf("step 1: platform_init\n"); fflush(stdout);
    eni_platform_init();

    printf("step 2: session_init\n"); fflush(stdout);
    memset(&sess, 0, sizeof(sess));
    eni_status_t rc = eni_session_init(&sess);
    printf("step 2 done: rc=%d\n", rc); fflush(stdout);

    printf("step 3: calibration_init\n"); fflush(stdout);
    memset(&cal, 0, sizeof(cal));
    rc = eni_calibration_init(&cal, 4, 256.0f);
    printf("step 3 done: rc=%d\n", rc); fflush(stdout);

    printf("step 4: impedance\n"); fflush(stdout);
    eni_calibration_start_impedance(&cal);
    float imp[4] = {10, 10, 10, 10};
    eni_calibration_submit_impedance(&cal, imp, 4);
    printf("step 4 done\n"); fflush(stdout);

    printf("step 5: baseline\n"); fflush(stdout);
    eni_calibration_start_baseline(&cal);
    for (int s = 0; s < 100; s++) {
        float samp[4] = {1.0f, 2.0f, 1.5f, 1.2f};
        eni_calibration_push_baseline_sample(&cal, samp, 4);
    }
    eni_calibration_finalize_baseline(&cal);
    printf("step 5 done\n"); fflush(stdout);

    printf("step 6: thresholds\n"); fflush(stdout);
    eni_calibration_compute_thresholds(&cal, 0.95f);
    printf("step 6 done\n"); fflush(stdout);

    printf("step 7: profile_save\n"); fflush(stdout);
    memset(&prof, 0, sizeof(prof));
    eni_profile_init(&prof, "test-user");
    rc = eni_profile_save(&prof, "test_profile_out.json");
    printf("step 7 done: rc=%d\n", rc); fflush(stdout);

    printf("step 8: cleanup\n"); fflush(stdout);
    eni_calibration_destroy(&cal);
    eni_session_destroy(&sess);

    printf("step 9: session.c checks\n"); fflush(stdout);
    check_ids_and_initial_state();
    check_null_and_uninitialised();
    check_subject_description_truncation();
    check_meta_capacity();
    check_meta_values();
    check_state_machine();
    check_direct_start_stop_and_callback_removal();
    check_elapsed_frozen_while_paused();
    printf("step 9 done: %d failed\n", s_checks_failed); fflush(stdout);

    printf("ALL DONE\n");
    return s_checks_failed ? 1 : 0;
}
