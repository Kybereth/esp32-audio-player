#pragma once
#include "app_config.h"
#include "driver/sdspi_host.h"
#include "esp_err.h"
#include "sdmmc_cmd.h"

namespace Hardware {
    class SdCard {
    public:
        SdCard() = default;
        ~SdCard() { deinit(); }
        SdCard(const SdCard&) = delete;
        SdCard& operator=(const SdCard&) = delete;

        esp_err_t init();
        void deinit();

    private:
        void init_spi_bus();

        sdspi_dev_handle_t _handle;
        sdmmc_card_t* _card{nullptr};
        bool _is_mounted{false};
        bool _spi_initializated{false};
    };
}  // namespace Hardware