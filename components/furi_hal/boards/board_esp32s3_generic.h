/**
 * @file board_diy_esp32s3_cc1101.h
 * Board definition: DIY ESP32-S3 with CC1101 and SD Card
 *
 * MCU:      ESP32-S3 (dual-core Xtensa LX7)
 * SubGHz:   CC1101 via SPI2_HOST
 * SD Card:  microSD via SPI3_HOST (separate bus)
 * Charger:  Battery management module via I2C
 */

#pragma once

/* ---- Board metadata ---- */
#define BOARD_NAME        "DIY ESP32-S3 CC1101"
#define BOARD_ID          "diy-s3-cc1101"
#define BOARD_TARGET      "esp32s3"

/* ---- Hardware Button Pins ---- */
#define BOARD_PIN_BUTTON_BOOT   0   /* BOOT button (GPIO0, active low) */
#define BOARD_PIN_BUTTON_KEY    UINT16_MAX  /* Not present */
#define BOARD_PIN_BATTERY_ADC   UINT16_MAX  /* Using charger module I2C instead */

/* ---- Rotary Encoder (optional — comment out if not used) ---- */
#define BOARD_PIN_ENCODER_A     4
#define BOARD_PIN_ENCODER_B     5
#define BOARD_PIN_ENCODER_BTN   0   /* Same as BOOT button */

/* ---- SD Card Pins (separate SPI3_HOST bus) ---- */
#define BOARD_PIN_SD_SCK        13
#define BOARD_PIN_SD_MOSI       11
#define BOARD_PIN_SD_MISO       12
#define BOARD_PIN_SD_CS         10
/* The card is on its own host here, so furi_hal_sd.c initializes SPI3_HOST from
 * the pins above. Without this the SD card would be clocked on the display's
 * SPI2 lines and BOARD_PIN_SD_SCK/SD_MOSI would be ignored. */
#define BOARD_SD_SPI_HOST       SPI3_HOST

/* ---- LCD Pins (ST7789V2 via SPI) ---- */
#define BOARD_PIN_LCD_MOSI      4
#define BOARD_PIN_LCD_SCLK      5
#define BOARD_PIN_LCD_DC        6
#define BOARD_PIN_LCD_CS        7
#define BOARD_PIN_LCD_RST       14
#define BOARD_PIN_LCD_BL        15  /* Backlight PWM (active low via P-FET) */

/* ---- LCD Display Configuration ---- */
#define BOARD_LCD_H_RES         320     /* Native width after swap_xy */
#define BOARD_LCD_V_RES         172     /* Native height after swap_xy */
#define BOARD_LCD_SPI_HOST      SPI2_HOST
#define BOARD_LCD_SPI_FREQ_HZ   (40 * 1000 * 1000)
#define BOARD_LCD_CMD_BITS      8
#define BOARD_LCD_PARAM_BITS    8
#define BOARD_LCD_SWAP_XY       true
#define BOARD_LCD_MIRROR_X      true
#define BOARD_LCD_MIRROR_Y      false
#define BOARD_LCD_INVERT_COLOR  true
#define BOARD_LCD_GAP_X         0
#define BOARD_LCD_GAP_Y         34
#define BOARD_LCD_BL_ACTIVE_LOW true    /* Backlight via P-channel high-side switch */

/* ---- Touch Controller (CST816S via I2C) ---- */
#define BOARD_PIN_TOUCH_SCL     8
#define BOARD_PIN_TOUCH_SDA     18
#define BOARD_PIN_TOUCH_RST     21
#define BOARD_PIN_TOUCH_INT     22
#define BOARD_TOUCH_I2C_ADDR    0x15
#define BOARD_TOUCH_I2C_PORT    I2C_NUM_0
#define BOARD_TOUCH_I2C_FREQ_HZ 200000
#define BOARD_TOUCH_I2C_TIMEOUT 1000    /* ticks */

/* Flipper framebuffer → display color mapping (RGB565, byte-swapped for SPI) */
#define BOARD_LCD_FG_COLOR      0x20FD  /* Orange 0xFD20 byte-swapped */
#define BOARD_LCD_BG_COLOR      0x0000  /* Black */


/* ---- SubGHz / CC1101 (separate SPI2_HOST bus) ---- */
#define BOARD_PIN_CC1101_SCK    48
#define BOARD_PIN_CC1101_MOSI   47
#define BOARD_PIN_CC1101_MISO   2
#define BOARD_PIN_CC1101_CSN    40
#define BOARD_PIN_CC1101_GDO0   5   /* CC1101 interrupt pin */

/* ---- ---- */
#define BOARD_PIN_NRF24_CE          UINT16_MAX
#define BOARD_PIN_NRF24_CSN         UINT16_MAX
#define BOARD_PIN_NRF24_IRQ         UINT16_MAX


/* ---- Features ---- */
#define BOARD_HAS_TOUCH         0
#define BOARD_HAS_ENCODER       0   /* Set to 0 if you didn't wire the encoder */
#define BOARD_HAS_SD_CARD       1
#define BOARD_HAS_BLE           1
#define BOARD_HAS_RGB_LED       0
#define BOARD_HAS_VIBRO         0
#define BOARD_HAS_SPEAKER       0
#define BOARD_HAS_IR            0
#define BOARD_HAS_IBUTTON       0
#define BOARD_HAS_RFID          0
#define BOARD_HAS_ANALOG_NAVIGATION 0
#define BOARD_HAS_NFC           0
#define BOARD_HAS_SUBGHZ        1   /* CC1101 present */
#define BOARD_HAS_MIC           0



/* ---- Power Management (not present on this board) ---- */
#define BQ27220_ADDR                    0x55
#define BQ25896_CHARGE_LIMIT            1280
#define FURI_HAL_POWER_VIRTUAL_CAPACITY_MAH (1300U)
