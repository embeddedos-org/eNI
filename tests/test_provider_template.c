// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
//
// providers/template: a copy of the template must be usable as a provider.
#include <stdio.h>
#include <string.h>
#include <assert.h>
#include "eni/provider_contract.h"
#include "template_provider.h"

int main(void)
{
    eni_provider_t prov;
    eni_event_t ev;
    eni_template_config_t cfg = { .num_channels = 4, .sample_rate_hz = 0 };

    memset(&prov, 0, sizeof(prov));
    assert(eni_provider_init(&prov, eni_template_get_ops(), "template0", &cfg) == ENI_OK);
    for (int round = 0; round < 2; round++) { /* start again after a stop */
        assert(eni_provider_start(&prov) == ENI_OK);
        assert(eni_provider_poll(&prov, &ev) == ENI_OK);
        assert(ev.type == ENI_EVENT_RAW);
        assert(strcmp(ev.source, "template") == 0);
        assert(ev.payload.raw.len == 4 * sizeof(float));
        assert(eni_provider_stop(&prov) == ENI_OK);
    }
    eni_provider_shutdown(&prov);
    assert(prov.ctx == NULL);

    /* A bad configuration is reported; no configuration means the defaults. */
    cfg.num_channels = ENI_TEMPLATE_MAX_CHANNELS + 1;
    assert(eni_provider_init(&prov, eni_template_get_ops(), "template0", &cfg) == ENI_ERR_CONFIG);
    assert(eni_provider_init(&prov, eni_template_get_ops(), "template0", NULL) == ENI_OK);
    assert(eni_provider_start(&prov) == ENI_OK);
    assert(eni_provider_poll(&prov, &ev) == ENI_OK);
    assert(ev.payload.raw.len == ENI_TEMPLATE_MAX_CHANNELS * sizeof(float));
    eni_provider_shutdown(&prov);

    printf("[PASS] provider_template\n");
    return 0;
}
