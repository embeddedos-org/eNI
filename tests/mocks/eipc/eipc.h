// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// The part of the eIPC C SDK header that common/src/eipc_bridge.c uses, so
// that the bridge can be tested without the SDK. A test defines the functions.

#ifndef EIPC_H
#define EIPC_H

#include <stdint.h>

#define EIPC_MAX_ARGS 16

typedef enum { EIPC_OK = 0, EIPC_ERR_INVALID = 2, EIPC_ERR_IO = 3 } eipc_status_t;

typedef struct { char key[64]; char value[256]; } eipc_kv_t;
typedef struct { int unused; } eipc_client_t;
typedef struct { uint8_t msg_type; } eipc_message_t;

eipc_status_t eipc_client_init(eipc_client_t *c, const char *service_id);
eipc_status_t eipc_client_connect(eipc_client_t *c, const char *address, const char *hmac_key);
eipc_status_t eipc_client_send_intent(eipc_client_t *c, const char *intent, float confidence);
eipc_status_t eipc_client_send_tool_request(eipc_client_t *c, const char *tool,
                                            const eipc_kv_t *args, int arg_count);
eipc_status_t eipc_client_receive(eipc_client_t *c, eipc_message_t *msg);
void          eipc_client_close(eipc_client_t *c);

#endif /* EIPC_H */
