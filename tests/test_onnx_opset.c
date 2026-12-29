// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
/*
 * Tests that the ONNX loader (common/nn/src/onnx_loader.c) reports the version
 * of the ONNX operator set, not that of another domain.
 */
#include <stdio.h>
#include <string.h>
#include "eni/onnx_loader.h"
#include "onnx_writer.h"

static int passed = 0;
static int failed = 0;

#define CHECK(cond, ...)                                   \
    do {                                                   \
        if (!(cond)) {                                     \
            printf("  FAIL: " __VA_ARGS__);                \
            printf("\n");                                  \
            failed++;                                      \
            return;                                        \
        }                                                  \
    } while (0)
#define PASS(name) do { printf("[PASS] %s\n", name); passed++; } while (0)

/* The parsed model holds an 8 KiB raw-data buffer, so keep it off the stack. */
static eni_onnx_model_t model;

/* OperatorSetIdProto { domain (1), version (2) }; domain NULL leaves the
 * field out, which means the default ONNX domain. */
static void add_opset(pb_msg_t *m, const char *domain, uint32_t version)
{
    static pb_msg_t op;
    op.len = 0;
    if (domain) pb_str(&op, 1, domain);
    pb_int(&op, 2, version);
    pb_sub(m, 8, &op);
}

static void test_other_domains_ignored(void)
{
    static const char *const onnx_domain[] = { NULL, "", "ai.onnx" };
    for (int i = 0; i < 3; i++) {
        static pb_msg_t m;
        m.len = 0;
        add_opset(&m, onnx_domain[i], 17);
        add_opset(&m, "ai.onnx.ml", 3);
        CHECK(eni_onnx_load_from_buffer(&model, m.data, m.len, NULL) == ENI_ONNX_OK, "load failed");
        CHECK(model.opset_version == 17, "case %d: opset_version %u, want 17", i,
              model.opset_version);
    }
    PASS("other_domains_ignored");
}

int main(void)
{
    printf("=== ONNX opset tests ===\n");
    test_other_domains_ignored();
    printf("=== %d passed, %d failed ===\n", passed, failed);
    return failed ? 1 : 0;
}
