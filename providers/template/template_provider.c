/**
 * @file template_provider.c
 * @brief Template provider implementation for third-party development.
 *
 * Copy this file and replace every "template" with your provider name.
 * Fill in the TODO sections with device-specific logic.
 *
 * SPDX-License-Identifier: MIT
 */

#include "template_provider.h"
#include <stdlib.h>
#include <string.h>

/* ---- Provider contract (eni/provider_contract.h) ------------------------ */

static eni_status_t tpl_prov_init(eni_provider_t *prov, const void *config)
{
    static const eni_template_config_t defaults = {
        .num_channels   = ENI_TEMPLATE_MAX_CHANNELS,
        .sample_rate_hz = ENI_TEMPLATE_SAMPLE_RATE,
    };
    eni_template_t *dev = (eni_template_t *)calloc(1, sizeof(*dev));
    if (!dev) return ENI_ERR_NOMEM;
    if (eni_template_init(dev, config ? (const eni_template_config_t *)config : &defaults) != 0) {
        free(dev);
        return ENI_ERR_CONFIG;
    }
    prov->ctx = dev;
    return ENI_OK;
}

static eni_status_t tpl_prov_start(eni_provider_t *prov)
{
    return eni_template_connect((eni_template_t *)prov->ctx) == 0 ? ENI_OK : ENI_ERR_CONNECT;
}

static eni_status_t tpl_prov_poll(eni_provider_t *prov, eni_event_t *ev)
{
    float samples[ENI_TEMPLATE_MAX_CHANNELS];
    uint32_t num_channels = 0;
    /* Return ENI_ERR_TIMEOUT instead when the device has no new data yet. */
    if (eni_template_poll((eni_template_t *)prov->ctx, samples, &num_channels, NULL) != 0)
        return ENI_ERR_IO;

    eni_status_t st = eni_event_init(ev, ENI_EVENT_RAW, "template");
    if (st != ENI_OK) return st;
    return eni_event_set_raw(ev, (const uint8_t *)samples, num_channels * sizeof(float));
}

static eni_status_t tpl_prov_stop(eni_provider_t *prov)
{
    return eni_template_disconnect((eni_template_t *)prov->ctx) == 0 ? ENI_OK : ENI_ERR_IO;
}

static void tpl_prov_shutdown(eni_provider_t *prov)
{
    if (!prov->ctx) return;
    eni_template_deinit((eni_template_t *)prov->ctx);
    free(prov->ctx);
    prov->ctx = NULL;
}

static const eni_provider_ops_t template_ops = {
    .name     = "template",
    .init     = tpl_prov_init,
    .poll     = tpl_prov_poll,
    .start    = tpl_prov_start,
    .stop     = tpl_prov_stop,
    .shutdown = tpl_prov_shutdown,
};

/* ---- Public API --------------------------------------------------------- */

int eni_template_init(eni_template_t *dev, const eni_template_config_t *config)
{
    if (!dev || !config) return -1;
    if (config->num_channels == 0 ||
        config->num_channels > ENI_TEMPLATE_MAX_CHANNELS) return -2;

    memset(dev, 0, sizeof(*dev));
    memcpy(&dev->config, config, sizeof(*config));

    if (dev->config.sample_rate_hz == 0) {
        dev->config.sample_rate_hz = ENI_TEMPLATE_SAMPLE_RATE;
    }

    /* TODO: perform device-specific initialisation here.
     *  - Configure communication interface (SPI, I2C, UART) via HAL
     *  - Verify device ID / firmware version
     *  - Set up default registers
     */

    dev->initialised = true;
    return 0;
}

int eni_template_connect(eni_template_t *dev)
{
    if (!dev) return -1;
    if (!dev->initialised) return -3;
    if (dev->connected) return -4;  /* Already connected */

    /* TODO: establish connection to your device.
     *  - Power on sequence
     *  - Handshake / authentication
     *  - Configure streaming parameters
     *  - Start data acquisition
     */

    dev->connected = true;
    return 0;
}

int eni_template_poll(eni_template_t *dev, float *samples,
                      uint32_t *num_channels, uint64_t *timestamp)
{
    if (!dev || !samples) return -1;
    if (!dev->initialised) return -3;
    if (!dev->connected) return -4;

    /* TODO: read samples from your device.
     *  - Read raw data from SPI/I2C/UART via HAL
     *  - Parse device-specific packet format
     *  - Convert raw ADC values to float (µV)
     *  - Handle packet sequencing and loss detection
     *  - Apply device-specific calibration
     */

    /* Placeholder: return zeros */
    memcpy(samples, dev->samples,
           dev->config.num_channels * sizeof(float));

    if (num_channels) *num_channels = dev->config.num_channels;
    if (timestamp)    *timestamp = 0;  /* TODO: provide real timestamp */

    return 0;
}

int eni_template_disconnect(eni_template_t *dev)
{
    if (!dev) return -1;
    if (!dev->initialised) return -3;

    /* TODO: gracefully disconnect from device.
     *  - Stop data streaming
     *  - Power down sequence
     *  - Release communication interface
     */

    dev->connected = false;
    return 0;
}

int eni_template_deinit(eni_template_t *dev)
{
    if (!dev) return -1;

    if (dev->connected) {
        eni_template_disconnect(dev);
    }

    /* TODO: release any device-specific resources.
     *  - De-initialise HAL peripherals
     *  - Release GPIO pins
     */

    memset(dev, 0, sizeof(*dev));
    return 0;
}

const eni_provider_ops_t *eni_template_get_ops(void)
{
    return &template_ops;
}
