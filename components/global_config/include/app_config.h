#pragma once

// Display
#define LCD_HOST SPI3_HOST
#define PIN_NUM_LCD_CLK 18
#define PIN_NUM_LCD_MOSI 23
#define PIN_NUM_LCD_MISO -1

#define PIN_NUM_LCD_DC 13
#define PIN_NUM_LCD_RST 21
#define PIN_NUM_LCD_CS 5
#define PIN_NUM_LCD_BCKL 4

#define LCD_H_RES 240
#define LCD_V_RES 240

// SD Card
#define SD_HOST SPI2_HOST
#define PIN_NUM_SD_CLK 25
#define PIN_NUM_SD_MOSI 33
#define PIN_NUM_SD_MISO 32
#define PIN_NUM_SD_CS 26

#define SD_MOUNT_POINT "/sdcard"

// I2S
#define PIN_NUM_I2S_BCK 14
#define PIN_NUM_I2S_LRCK 15
#define PIN_NUM_I2S_DIN 2

// WiFi
#define WIFI_SSID "MUSIC-PLAYER"
#define WIFI_PASSWORD_LEN 8
