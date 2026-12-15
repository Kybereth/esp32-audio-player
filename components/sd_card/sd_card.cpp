#include "sd_card.h"
#include "app_config.h"
#include "driver/sdmmc_types.h"
#include "driver/sdspi_host.h"
#include "driver/spi_master.h"
#include "esp_err.h"
#include "esp_vfs_fat.h"
#include "sdmmc_cmd.h"

namespace Hardware {
    void SdCard::init_spi_bus() {
        gpio_pullup_en((gpio_num_t)PIN_NUM_SD_MISO);
        gpio_pullup_en((gpio_num_t)PIN_NUM_SD_MOSI);
        gpio_pullup_en((gpio_num_t)PIN_NUM_SD_CS);

        spi_bus_config_t bus_cfg = {.mosi_io_num = PIN_NUM_SD_MOSI,
                                    .miso_io_num = PIN_NUM_SD_MISO,
                                    .sclk_io_num = PIN_NUM_SD_CLK,
                                    .quadwp_io_num = -1,
                                    .quadhd_io_num = -1,
                                    .max_transfer_sz = 16384};
        ESP_ERROR_CHECK(spi_bus_initialize(SD_HOST, &bus_cfg, SPI_DMA_CH_AUTO));
    }

    static esp_err_t (*orig_do_transaction)(int slot, sdmmc_command_t* cmdinfo) = nullptr;
    static esp_err_t my_custom_tansaction(int slot, sdmmc_command_t* cmdinfo) {
        if (cmdinfo->opcode == 59) {
            cmdinfo->error = ESP_OK;
            cmdinfo->response[0] = 0;
            return ESP_OK;
        }
        return orig_do_transaction(slot, cmdinfo);
    }

    esp_err_t SdCard::init() {

        init_spi_bus();

        sdmmc_host_t host = SDSPI_HOST_DEFAULT();
        host.slot = SD_HOST;
        host.max_freq_khz = 8000;
        // host.max_freq_khz = 9443;

        orig_do_transaction = host.do_transaction;
        host.do_transaction = my_custom_tansaction;

        sdspi_device_config_t slot_config = SDSPI_DEVICE_CONFIG_DEFAULT();
        slot_config.host_id = SD_HOST;
        slot_config.gpio_cs = (gpio_num_t)PIN_NUM_SD_CS;

        esp_vfs_fat_sdmmc_mount_config_t mount_config = {
            .format_if_mount_failed = false, .max_files = 2, .allocation_unit_size = 16 * 1024};

        esp_err_t ret = esp_vfs_fat_sdspi_mount(SD_MOUNT_POINT, &host, &slot_config, &mount_config, &_card);
        if (ret != ESP_OK) {
            return ret;
        }

        _is_mounted = true;
        return ESP_OK;
    }

    void SdCard::deinit() {
        if (_is_mounted) {
            esp_vfs_fat_sdcard_unmount(SD_MOUNT_POINT, _card);
            _is_mounted = false;
            _card = nullptr;
        }

        if (_spi_initializated) {
            spi_bus_free(SD_HOST);
            _spi_initializated = false;
        }
    }
}  // namespace Hardware
