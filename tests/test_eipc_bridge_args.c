// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// Test: common/src/eipc_bridge.c — arguments of a tool request

#include <stdio.h>
#include <string.h>
#include "eni/eipc_bridge.h"

static int failures = 0;

static void expect(int ok, const char *what)
{
    printf("[%s] %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok) failures++;
}

/* ---- The SDK functions, replaced ---- */
static int sent_requests = 0;
static int sent_arg_count = 0;
static eipc_kv_t sent_last;

eipc_status_t eipc_client_init(eipc_client_t *c, const char *service_id)
{ (void)c; (void)service_id; return EIPC_OK; }

eipc_status_t eipc_client_connect(eipc_client_t *c, const char *address, const char *hmac_key)
{ (void)c; (void)address; (void)hmac_key; return EIPC_OK; }

eipc_status_t eipc_client_send_intent(eipc_client_t *c, const char *intent, float confidence)
{ (void)c; (void)intent; (void)confidence; return EIPC_OK; }

eipc_status_t eipc_client_send_tool_request(eipc_client_t *c, const char *tool,
                                            const eipc_kv_t *args, int arg_count)
{
    (void)c; (void)tool;
    sent_requests++;
    sent_arg_count = arg_count;
    if (arg_count > 0) sent_last = args[arg_count - 1];
    return EIPC_OK;
}

eipc_status_t eipc_client_receive(eipc_client_t *c, eipc_message_t *msg)
{ (void)c; (void)msg; return EIPC_ERR_IO; }

void eipc_client_close(eipc_client_t *c) { (void)c; }

int main(void)
{
    eni_eipc_bridge_t bridge;
    eni_kv_t args[EIPC_MAX_ARGS + 1];
    for (int i = 0; i <= EIPC_MAX_ARGS; i++) { args[i].key = "key"; args[i].value = "1"; }

    expect(eni_eipc_bridge_init(&bridge, ENI_EIPC_MODE_DUAL) == ENI_OK, "init");
    expect(eni_eipc_bridge_connect(&bridge, "addr", "key", "eni") == ENI_OK, "connect");

    expect(eni_eipc_bridge_send_tool_request(&bridge, "tool", args, EIPC_MAX_ARGS) == ENI_OK &&
           sent_requests == 1 && sent_arg_count == EIPC_MAX_ARGS, "as many arguments as fit");
    expect(eni_eipc_bridge_send_tool_request(&bridge, "tool", args, EIPC_MAX_ARGS + 1) == ENI_ERR_OVERFLOW &&
           sent_requests == 1, "one more is refused and not sent");

    char value[sizeof(sent_last.value) + 1];
    memset(value, 'x', sizeof(value));
    value[sizeof(value) - 1] = '\0';
    args[0].value = value;
    expect(eni_eipc_bridge_send_tool_request(&bridge, "tool", args, 1) == ENI_ERR_OVERFLOW &&
           sent_requests == 1, "a value that is too long is refused and not sent");
    value[sizeof(value) - 2] = '\0';
    expect(eni_eipc_bridge_send_tool_request(&bridge, "tool", args, 1) == ENI_OK &&
           strcmp(sent_last.value, value) == 0, "the longest value that fits is sent whole");

    char key[sizeof(sent_last.key) + 1];
    memset(key, 'k', sizeof(key));
    key[sizeof(key) - 1] = '\0';
    args[0].key = key;
    expect(eni_eipc_bridge_send_tool_request(&bridge, "tool", args, 1) == ENI_ERR_OVERFLOW &&
           sent_requests == 2, "a key that is too long is refused and not sent");

    expect(eni_eipc_bridge_send_tool_request(&bridge, "tool", NULL, 0) == ENI_OK &&
           sent_arg_count == 0, "no arguments");
    eni_eipc_bridge_close(&bridge);
    return failures > 0 ? 1 : 0;
}
