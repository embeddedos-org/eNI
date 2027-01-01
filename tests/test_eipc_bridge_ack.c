// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// Test: common/src/eipc_bridge.c — polling for an acknowledgement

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
static eipc_status_t receive_status = EIPC_OK;

eipc_status_t eipc_client_init(eipc_client_t *c, const char *service_id)
{ (void)c; (void)service_id; return EIPC_OK; }

eipc_status_t eipc_client_connect(eipc_client_t *c, const char *address, const char *hmac_key)
{ (void)c; (void)address; (void)hmac_key; return EIPC_OK; }

eipc_status_t eipc_client_send_intent(eipc_client_t *c, const char *intent, float confidence)
{ (void)c; (void)intent; (void)confidence; return EIPC_OK; }

eipc_status_t eipc_client_send_tool_request(eipc_client_t *c, const char *tool,
                                            const eipc_kv_t *args, int arg_count)
{ (void)c; (void)tool; (void)args; (void)arg_count; return EIPC_OK; }

eipc_status_t eipc_client_receive(eipc_client_t *c, eipc_message_t *msg)
{ (void)c; memset(msg, 0, sizeof(*msg)); return receive_status; }

void eipc_client_close(eipc_client_t *c) { (void)c; }

int main(void)
{
    eni_eipc_bridge_t bridge;
    expect(eni_eipc_bridge_init(&bridge, ENI_EIPC_MODE_DUAL) == ENI_OK, "init");
    expect(eni_eipc_bridge_poll_ack(&bridge) == ENI_ERR_CONNECT, "poll before connect");
    expect(eni_eipc_bridge_connect(&bridge, "addr", "key", "eni") == ENI_OK, "connect");

    expect(eni_eipc_bridge_poll_ack(&bridge) == ENI_OK, "a received message is ENI_OK");
    expect(bridge.ack_count == 1 && bridge.error_count == 0, "and is counted");

    receive_status = EIPC_ERR_IO; /* what the SDK returns after the peer closed */
    expect(eni_eipc_bridge_poll_ack(&bridge) == ENI_ERR_RUNTIME, "a failed receive is an error");
    expect(bridge.ack_count == 1 && bridge.error_count == 1, "and is counted as one");

    eni_eipc_bridge_close(&bridge);
    return failures > 0 ? 1 : 0;
}
