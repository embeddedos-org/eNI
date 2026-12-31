// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
//
// providers/lsl: the network part is a stub and must not report success.
#include <stdio.h>
#include <string.h>
#include <assert.h>
#include "lsl_provider.h"

int main(void)
{
    eni_lsl_provider_t lsl;
    float sample[8] = { 1.0f };
    uint32_t count = 99;

    memset(&lsl, 0, sizeof(lsl));
    assert(eni_lsl_provider_init(&lsl, NULL) == ENI_OK);
    assert(eni_lsl_provider_start(&lsl) == ENI_OK);

    /* No sample leaves the process, so push must not claim that it did. */
    assert(eni_lsl_provider_push_sample(&lsl, sample, 8) == ENI_ERR_UNSUPPORTED);
    assert(eni_lsl_provider_push_sample(&lsl, sample, 0) == ENI_ERR_INVALID);
    assert(eni_lsl_provider_push_sample(&lsl, sample, ENI_LSL_SAMPLE_MAX + 1) == ENI_ERR_OVERFLOW);
    assert(eni_lsl_provider_pull_sample(&lsl, sample, 8, &count) == ENI_ERR_TIMEOUT);
    assert(count == 0);

    eni_lsl_provider_shutdown(&lsl);
    assert(eni_lsl_provider_push_sample(&lsl, sample, 8) == ENI_ERR_IO);
    printf("[PASS] provider_lsl\n");
    return 0;
}
