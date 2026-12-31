// SPDX-License-Identifier: MIT
// Tests for the ONI compliance layer (integrations/oni)

#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "eni/oni_compliance.h"

static eni_oni_context_t ctx;
static eni_oni_frame_t   frame;

int main(void)
{
    eni_oni_stream_config_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.sample_rate = 256;
    cfg.num_channels = 8;

    assert(eni_oni_init(&ctx, 1u) == ENI_ONI_OK);
    cfg.stream_id = 10;
    assert(eni_oni_configure_stream(&ctx, &cfg) == ENI_ONI_OK);
    cfg.stream_id = 20;
    assert(eni_oni_configure_stream(&ctx, &cfg) == ENI_ONI_OK);

    /* Every start makes all configured streams readable; stop ends that */
    for (int run = 0; run < 2; run++) {
        assert(eni_oni_start(&ctx) == ENI_ONI_OK);
        assert(eni_oni_read_frame(&ctx, 10, &frame) == ENI_ONI_OK);
        assert(eni_oni_read_frame(&ctx, 20, &frame) == ENI_ONI_OK);
        assert(frame.stream_id == 20u);
        assert(eni_oni_stop(&ctx) == ENI_ONI_OK);
        assert(eni_oni_read_frame(&ctx, 10, &frame) == ENI_ONI_ERR_STREAM);
    }

    eni_oni_deinit(&ctx);
    printf("[PASS] oni restart\n");
    return 0;
}
