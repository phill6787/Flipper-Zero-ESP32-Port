/**
 * @file board_freenove_s3_display.h
 * Board definition: Freenove ESP32-S3 Display (2.8", ES3C28P / ES3N28P)
 *
 * MCU:       ESP32-S3R8 (dual-core Xtensa LX7, 8 MB OPI PSRAM, 16 MB QSPI flash)
 * Display:   ILI9341V 240x320 IPS TFT, 4-wire SPI (mounted landscape → 320x240)
 * Input:     Navigation potentiometer (analog knob) + 4 buttons (no touch fitted)
 *              pot turn CW/CCW    = Down/Up (virtual detents on ADC1_CH1)
 *              BOOT (GPIO0)       = Ok (short) / Back (long)
 *              KEY  (GPIO3)       = Back
 *              BTN2 (GPIO13)      = Left
 *              BTN3 (GPIO6)       = Right
 * Audio:     ES8311 codec, I2C @ 0x18 + FM8002E amplifier (enable GPIO1, active low)
 * SD Card:   microSD in native SDIO mode (CLK=38, CMD=40, D0=39)
 * RGB LED:   WS2812B x1 (GPIO42)
 * Battery:   ADC on GPIO9 through a x2 voltage divider
 * Expansion: header pins GPIO2 / GPIO3 / GPIO14 / GPIO21 — the pot wiper uses 2
 *            and the Back button 3; 14 and 21 stay free for an external module
 *            (CC1101 etc.). Nothing wireless is populated on the board itself,
 *            so all radio features default to OFF.
 *
 * Pin reference: Freenove/LCDWIKI ES3C28P schematic + Bruce firmware
 * boards/Frenove-s3-Display/pins_arduino.h.
 */

#pragma once

#include <stdint.h>

/* ---- Board metadata ---- */
#define BOARD_NAME        "Freenove ESP32-S3 Display 2.8\""
/* Kurz-ID = Release-Ordner unter https://sor3nt.github.io/release/<BOARD_ID>/latest */
#define BOARD_ID          "freenove_s3_display"
#define BOARD_TARGET      "esp32s3"

/* ---- Hardware Button Pins ----
 * All buttons are active-low switches to GND with internal pull-ups. Unwired
 * buttons simply read released, so you can comment out BTN2/BTN3 to drop them. */
#define BOARD_PIN_BUTTON_BOOT   0   /* BOOT button (GPIO0, active low; also enters the bootloader when held at reset) */
#define BOARD_PIN_BUTTON_KEY    3   /* dedicated Back button (GPIO3 — strapping pin: JTAG source select, fine as a switch, just don't hold it during reset) */
#define BOARD_PIN_BUTTON_2      13  /* Left (GPIO13 is wired to the ILI9341 SDO — safe: this driver never reads the panel) */
#define BOARD_PIN_BUTTON_3      6   /* Right (GPIO6 is ES8311 ASDOUT — safe while the codec stays uninitialized) */
#define BOARD_PIN_BATTERY_ADC   9   /* ANALOG_BAT_PIN, x2 divider (2500mV=0%, 4200mV=100%) */

/* ---- Navigation potentiometer (analog knob — NOT a quadrature encoder) ----
 * Wiring: one pot end to 3.3V, the other end to GND, the wiper to the ADC pin.
 * The reading is quantized into virtual detents: turning the knob CW (rising
 * value) walks menus Down, CCW walks Up — encoder feel without detent hardware.
 * MUST be an ADC1 pin: ADC2 is unavailable while WiFi is running. */
#define BOARD_PIN_POT_ADC       2    /* wiper — GPIO2 = ADC1_CH1 */
#define BOARD_POT_DETENTS       32   /* virtual detents across the travel */
#define BOARD_POT_DEADBAND      24   /* ADC counts of hysteresis at each detent boundary */
#define BOARD_POT_MIN_RAW       0    /* trim: raw reading at the CCW end stop */
#define BOARD_POT_MAX_RAW       4095 /* trim: raw reading at the CW end stop */

/* ---- LCD Pins (ILI9341V via SPI) ---- */
#define BOARD_PIN_LCD_MOSI      11
#define BOARD_PIN_LCD_SCLK      12
#define BOARD_PIN_LCD_DC        46
#define BOARD_PIN_LCD_CS        10
#define BOARD_PIN_LCD_RST       UINT16_MAX /* RESX is tied to the board reset — no host control */
#define BOARD_PIN_LCD_BL        45  /* Backlight (LEDC PWM), active high */

/* ---- LCD Display Configuration ---- */
/* Panel is physically 240x320 portrait; TFT_eSPI rotation 1 (= esp_lcd swap_xy +
 * mirror_x) turns it into the 320x240 landscape orientation the UI expects. */
#define BOARD_LCD_H_RES         320
#define BOARD_LCD_V_RES         240
#define BOARD_LCD_SPI_HOST      SPI2_HOST
#define BOARD_LCD_SPI_FREQ_HZ   (40 * 1000 * 1000)
#define BOARD_LCD_CMD_BITS      8
#define BOARD_LCD_PARAM_BITS    8
#define BOARD_LCD_SWAP_XY       true
#define BOARD_LCD_MIRROR_X      true
#define BOARD_LCD_MIRROR_Y      false
#define BOARD_LCD_INVERT_COLOR  true    /* ILI9341 needs INVON on this panel */
#define BOARD_LCD_GAP_X         0
#define BOARD_LCD_GAP_Y         0
#define BOARD_LCD_BL_ACTIVE_LOW false   /* TFT_BACKLIGHT_ON is HIGH */
#define BOARD_LCD_COLOR_ORDER_BGR false /* RGB element order with esp_lcd driver */

/* Selects the ILI9341 panel driver instead of the ST7789 one (see furi_hal_display.c) */
#define BOARD_LCD_PANEL_ILI9341 1

/* Flipper framebuffer → display color mapping (RGB565, byte-swapped for the S3 SPI).
 * Both values are starting points taken from the T-Embed (same S3 SPI path): if the
 * panel comes up with R/B swapped on hardware, flip BOARD_LCD_COLOR_ORDER_BGR to
 * true, and/or use BOARD_LCD_FG_COLOR_RB as the foreground color. */
#define BOARD_LCD_FG_COLOR      0xA0FD  /* Flipper Orange 0xFDA0 byte-swapped */
#define BOARD_LCD_FG_COLOR_RB   0x5F03  /* Same orange with R/B swapped — post-flash BGR state */
#define BOARD_LCD_BG_COLOR      0x0000  /* Black */

/* ---- SD Card Pins ----
 * The board wires the microSD socket to the SDIO/MMC pads (CLK=GPIO38, CMD=GPIO40,
 * D0=GPIO39), NOT to SPI. The port's SD HAL is SDSPI-only, so BOARD_HAS_SD_CARD is
 * 0 until an SDMMC path exists. The two pins below only exist to give the shared
 * LCD/SD SPI2 bus a valid device-select/MISO number in furi_hal_display.c; with no
 * SPI card wired to them they are never selected. */
#define BOARD_PIN_SD_CS         40  /* SDIO CMD  — unused (no SPI card) */
#define BOARD_PIN_SD_MISO       39  /* SDIO D0   — unused (no SPI card) */

/* ---- Touch Controller — NOT FITTED (encoder + buttons input) ---- */
#define BOARD_PIN_TOUCH_SCL     UINT16_MAX
#define BOARD_PIN_TOUCH_SDA     UINT16_MAX
#define BOARD_PIN_TOUCH_RST     UINT16_MAX
#define BOARD_PIN_TOUCH_INT     UINT16_MAX
#define BOARD_TOUCH_I2C_ADDR    0x00
#define BOARD_TOUCH_I2C_PORT    I2C_NUM_0
#define BOARD_TOUCH_I2C_FREQ_HZ 0
#define BOARD_TOUCH_I2C_TIMEOUT 0

/* ---- Expansion header SPI (external CC1101 / NRF24 — user wired) ----
 * Header pins: GPIO2, GPIO3, GPIO14, GPIO21. A CC1101 needs SCK/MOSI/MISO/CSN/GDO0
 * (5 wires) but only 4 pins are exposed, so GDO0 is left unmapped: wire it to a
 * spare pad and set BOARD_PIN_CC1101_GDO0 before enabling BOARD_HAS_SUBGHZ. */
#define BOARD_PIN_CC1101_SCK    48
#define BOARD_PIN_CC1101_CSN    40
#define BOARD_PIN_CC1101_MISO   2
#define BOARD_PIN_CC1101_MOSI   47
#define BOARD_PIN_CC1101_GDO0   5
#define BOARD_CC1101_SPI_SHARED 0   /* Bit-banged on the expansion pins, not the LCD bus */

#define BOARD_PIN_NRF24_SCK     BOARD_PIN_CC1101_SCK
#define BOARD_PIN_NRF24_MISO    BOARD_PIN_CC1101_MISO
#define BOARD_PIN_NRF24_MOSI    BOARD_PIN_CC1101_MOSI
#define BOARD_PIN_NRF24_CSN     BOARD_PIN_CC1101_CSN
#define BOARD_PIN_NRF24_CE      UINT16_MAX  /* no spare pin — wire CE before enabling */

/* ---- Infrared (external LED/receiver on the expansion header) ---- */
#define BOARD_PIN_IR_TX         3
#define BOARD_PIN_IR_RX         2

/* ---- Speaker (ES8311 I2S codec + FM8002E amp) ----
 * Pins are documented for bring-up, but BOARD_HAS_SPEAKER is 0: driving this codec
 * needs an I2C register init (ES8311 @ 0x18) plus the amp enable line, which the
 * port's plain I2S speaker HAL does not do yet. */
#define BOARD_PIN_SPEAKER_BCLK  5   /* ES8311 BCLK */
#define BOARD_PIN_SPEAKER_WCLK  7   /* ES8311 LRCK / WCLK */
#define BOARD_PIN_SPEAKER_DOUT  8   /* ES8311 SDIN */
#define BOARD_PIN_CODEC_MCLK    4   /* ES8311 MCLK (not used by the current HAL) */
#define BOARD_PIN_AMP_EN        1   /* FM8002E enable, active low */

/* ---- WS2812B RGB LED ---- */
#define BOARD_PIN_WS2812_DATA   42
#define BOARD_WS2812_LED_COUNT  1

/* ---- Microphone ----
 * The MEMS mic (LMA2718B381) feeds the ES8311 analog input — there is no I2S PDM
 * microphone, so the PDM path stays off. */
#define BOARD_PIN_MIC_DATA      UINT16_MAX
#define BOARD_PIN_MIC_CLK       UINT16_MAX

/* ---- Qwiic / external I2C (same bus as touch + ES8311) ---- */
#define BOARD_PIN_QWIIC_SDA     16
#define BOARD_PIN_QWIIC_SCL     15

/* ---- Features ----
 * Wireless/audio features are off: the board ships with no radios, no NFC and no
 * speaker codec bring-up. Flip the flags once the corresponding piece is wired up
 * and implemented (see the pin notes above). */
#define BOARD_HAS_TOUCH         0
#define BOARD_HAS_ENCODER       0
#define BOARD_HAS_ANALOG_NAVIGATION 1 /* navigation potentiometer (see above) */
#define BOARD_HAS_SD_CARD       0   /* SDIO socket — needs an SDMMC driver (see above) */
#define BOARD_HAS_BLE           1
#define BOARD_HAS_RGB_LED       1
#define BOARD_HAS_VIBRO         0
#define BOARD_HAS_SPEAKER       0
#define BOARD_HAS_IR            0
#define BOARD_HAS_IBUTTON       0
#define BOARD_HAS_RFID          0
#define BOARD_HAS_NFC           0
#define BOARD_HAS_SUBGHZ        0   /* external CC1101 on the expansion header */
#define BOARD_HAS_NRF24         0   /* external NRF24 on the expansion header */
#define BOARD_HAS_MIC           0
#define BOARD_HAS_DISPLAY_BACKLIGHT 1

/* ---- Power Management ----
 * No fuel gauge / smart charger: the board charges through a TP4054 and reports the
 * pack voltage on GPIO9 through a /2 divider (hence the divider-ratio override). */
#define BQ27220_ADDR                    0x55
#define BQ25896_CHARGE_LIMIT            1280
#define FURI_HAL_POWER_ADC_DIVIDER_RATIO (2.0f)
#define FURI_HAL_POWER_VIRTUAL_CAPACITY_MAH (1500U)