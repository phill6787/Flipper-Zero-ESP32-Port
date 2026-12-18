/**
 * @file target_input.c
 * Input driver for the Freenove ESP32-S3 Display 2.8": navigation potentiometer
 * + buttons (no touch is fitted on this board).
 *
 * Potentiometer (BOARD_PIN_POT_ADC — must be an ADC1 pin):
 *   the wiper voltage is quantized into virtual detents; turning the knob CW
 *   (rising value) emits InputKeyDown, CCW emits InputKeyUp — encoder feel
 *   without detent hardware. The ADC1 oneshot unit is SHARED with the battery
 *   gauge via furi_hal_power_get_adc_handle() (the ESP-IDF oneshot driver
 *   allows exactly one handle per ADC unit). ADC2 is unusable while WiFi runs,
 *   which is why the pot must sit on an ADC1 pin.
 *
 * Buttons:
 *   BOOT (GPIO0)           -> Ok (short) / Back (long)
 *   KEY  (GPIO3)           -> Back
 *   BTN2 (GPIO13)          -> Left
 *   BTN3 (GPIO6)           -> Right
 */

#include "target_input.h"

#include <furi_hal_power.h>
#include <furi_hal_resources.h>
#include <boards/board.h>
#include <driver/gpio.h>
#include <esp_adc/adc_oneshot.h>
#include <esp_err.h>

#define TAG "InputPot"

/* Timing constants */
#define INPUT_DEBOUNCE_POLLS        2U
#define INPUT_LONG_PRESS_MS         500U
#define INPUT_REPEAT_MS             200U

/* Maximum number of virtual detents emitted per poll (fast knob spins) */
#define INPUT_POT_MAX_STEPS_PER_POLL 8

/* Potentiometer state */
static adc_oneshot_unit_handle_t pot_adc = NULL; /* shared ADC1 handle (battery) */
static adc_channel_t pot_channel;
static int pot_index;        /* current virtual detent 0..BOARD_POT_DETENTS-1 */
static bool pot_ready;

/* Button state (reusable for any GPIO button) */
typedef struct {
    gpio_num_t gpio;
    bool inverted;          /* true = active-low */
    bool raw_pressed;
    bool debounced_pressed;
    uint8_t debounce_polls;
    uint32_t press_started_at;
    bool long_press_sent;
    uint32_t last_repeat_at;
    bool had_encoder_rotation; /* encoder rotated while this button was held */
    bool rotation_guarded;     /* press landed inside a turn — emit nothing on release */
} ButtonState;

static ButtonState boot_btn;
static ButtonState key_btn;
#ifdef BOARD_PIN_BUTTON_2
static ButtonState btn2;
#endif
#ifdef BOARD_PIN_BUTTON_3
static ButtonState btn3;
#endif

/* --- helpers --- */

static void input_publish(FuriPubSub* pubsub, InputKey key, InputType type, uint32_t sequence) {
    InputEvent event = {
        .sequence_source = INPUT_SEQUENCE_SOURCE_HARDWARE,
        .sequence_counter = sequence,
        .key = key,
        .type = type,
    };
    furi_pubsub_publish(pubsub, &event);
}

static void input_emit_short(FuriPubSub* pubsub, InputKey key, uint32_t sequence) {
    input_publish(pubsub, key, InputTypePress, sequence);
    input_publish(pubsub, key, InputTypeShort, sequence);
    input_publish(pubsub, key, InputTypeRelease, sequence);
}

static bool button_is_pressed(ButtonState* btn) {
    int level = gpio_get_level(btn->gpio);
    return btn->inverted ? (level == 0) : (level != 0);
}

static void button_init_gpio(gpio_num_t pin, bool pull_up) {
    gpio_config_t config = {
        .pin_bit_mask = (1ULL << pin),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = pull_up ? GPIO_PULLUP_ENABLE : GPIO_PULLUP_DISABLE,
        .pull_down_en = pull_up ? GPIO_PULLDOWN_DISABLE : GPIO_PULLDOWN_ENABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    esp_err_t err = gpio_config(&config);
    if(err != ESP_OK) {
        FURI_LOG_E(TAG, "GPIO %d config failed: %s", pin, esp_err_to_name(err));
    }
}

static void button_init_state(ButtonState* btn, gpio_num_t gpio, bool inverted) {
    btn->gpio = gpio;
    btn->inverted = inverted;
    btn->raw_pressed = button_is_pressed(btn);
    btn->debounced_pressed = btn->raw_pressed;
    btn->debounce_polls = INPUT_DEBOUNCE_POLLS;
    btn->press_started_at = 0;
    btn->long_press_sent = false;
    btn->last_repeat_at = 0;
    btn->had_encoder_rotation = false;
    btn->rotation_guarded = false;
}

/* Generic button: debounced press/release; on release without a long press or an
 * encoder rotation the short_key is emitted, a held button emits long_key
 * Press/Long once and then Repeats. */
static void button_poll(
    ButtonState* btn,
    FuriPubSub* pubsub,
    InputKey short_key,
    InputKey long_key,
    uint32_t now,
    uint32_t long_press_ticks,
    uint32_t repeat_ticks,
    uint32_t* sequence_counter) {
    bool raw = button_is_pressed(btn);

    /* Debounce */
    if(raw == btn->raw_pressed) {
        if(btn->debounce_polls < INPUT_DEBOUNCE_POLLS) {
            btn->debounce_polls++;
        }
    } else {
        btn->raw_pressed = raw;
        btn->debounce_polls = 1;
    }

    if(btn->debounce_polls < INPUT_DEBOUNCE_POLLS) return;
    if(btn->debounced_pressed == btn->raw_pressed) {
        /* Held-down handling: long press + repeat */
        if(btn->debounced_pressed) {
            uint32_t held = now - btn->press_started_at;
            if(!btn->long_press_sent && held >= long_press_ticks) {
                btn->long_press_sent = true;
                btn->last_repeat_at = now;
                input_publish(pubsub, long_key, InputTypePress, ++(*sequence_counter));
                input_publish(pubsub, long_key, InputTypeLong, *sequence_counter);
            } else if(btn->long_press_sent && (now - btn->last_repeat_at) >= repeat_ticks) {
                btn->last_repeat_at = now;
                input_publish(pubsub, long_key, InputTypeRepeat, *sequence_counter);
            }
        }
        return;
    }

    /* State changed */
    btn->debounced_pressed = btn->raw_pressed;

    if(btn->debounced_pressed) {
        /* Press */
        btn->press_started_at = now;
        btn->long_press_sent = false;
        btn->had_encoder_rotation = false;
    } else {
        /* Release */
        if(!btn->long_press_sent) {
            if(!btn->had_encoder_rotation) {
                /* Short press without rotation → emit short_key */
                input_emit_short(pubsub, short_key, ++(*sequence_counter));
            }
            /* If the encoder rotated while held, Left/Right already went out — skip */
        } else {
            /* End of long press */
            input_publish(pubsub, long_key, InputTypeRelease, *sequence_counter);
        }
        btn->had_encoder_rotation = false;
    }
}

/* --- Navigation potentiometer --- */

static void pot_init(void) {
    const int io = BOARD_PIN_POT_ADC;
    adc_unit_t unit = ADC_UNIT_1;
    adc_channel_t channel = 0;
    esp_err_t err = adc_oneshot_io_to_channel(io, &unit, &channel);
    if(err != ESP_OK) {
        FURI_LOG_E(TAG, "GPIO %d is not an ADC pad: %s", io, esp_err_to_name(err));
        return;
    }
    if(unit != ADC_UNIT_1) {
        /* ADC2 is unavailable while WiFi is on — the knob would die as soon as
         * a wireless app starts. Use an ADC1 pin (GPIO1..GPIO10). */
        FURI_LOG_E(TAG, "GPIO %d is on ADC2 — the pot must be on an ADC1 pin "
                        "(GPIO1..GPIO10); ADC2 does not work while WiFi runs",
                   io);
        return;
    }
    pot_channel = channel;
}

static void pot_ensure_adc(void) {
    if(pot_ready) return;
    /* The battery gauge owns the single ADC1 oneshot handle — borrow it. */
    adc_oneshot_unit_handle_t handle = furi_hal_power_get_adc_handle();
    if(!handle) return; /* power HAL has not set up the ADC unit yet — retry later */

    const adc_oneshot_chan_cfg_t cfg = {
        .atten = ADC_ATTEN_DB_12,
        .bitwidth = ADC_BITWIDTH_DEFAULT,
    };
    esp_err_t err = adc_oneshot_config_channel(handle, pot_channel, &cfg);
    if(err != ESP_OK) {
        FURI_LOG_E(TAG, "ADC channel config failed: %s", esp_err_to_name(err));
        return;
    }
    pot_adc = handle;
    pot_ready = true;
    FURI_LOG_I(TAG, "Pot on GPIO%d (ADC1 ch %d) ready", BOARD_PIN_POT_ADC, pot_channel);
}

/* Map the wiper into a virtual detent and emit Up/Down per detent crossed.
 * Hysteresis at each boundary keeps a pot resting near an edge from chattering. */
static void pot_poll(FuriPubSub* pubsub, uint32_t* sequence_counter) {
    pot_ensure_adc();
    if(!pot_ready) return;

    int raw = 0;
    if(adc_oneshot_read(pot_adc, pot_channel, &raw) != ESP_OK) return;
    if(raw < BOARD_POT_MIN_RAW) raw = BOARD_POT_MIN_RAW;
    if(raw > BOARD_POT_MAX_RAW) raw = BOARD_POT_MAX_RAW;

    const int span = BOARD_POT_MAX_RAW - BOARD_POT_MIN_RAW;
    const int step = span / BOARD_POT_DETENTS;
    if(step <= 0) return;

    int idx = (raw - BOARD_POT_MIN_RAW) / step;
    if(idx >= BOARD_POT_DETENTS) idx = BOARD_POT_DETENTS - 1;
    if(idx == pot_index) return;

    const int dir = (idx > pot_index) ? 1 : -1;
    /* Raw value of the boundary between the current and the next detent */
    const int boundary =
        (dir > 0 ? pot_index + 1 : pot_index) * step + BOARD_POT_MIN_RAW;
    const int travel = (dir > 0) ? (raw - boundary) : (boundary - raw);
    if(travel < BOARD_POT_DEADBAND) {
        /* Hovering at the boundary — wait until the wiper is clearly past it */
        return;
    }

    int steps = idx - pot_index;
    pot_index = idx;
    if(steps > INPUT_POT_MAX_STEPS_PER_POLL) steps = INPUT_POT_MAX_STEPS_PER_POLL;
    if(steps < -INPUT_POT_MAX_STEPS_PER_POLL) steps = -INPUT_POT_MAX_STEPS_PER_POLL;
    for(int i = 0; i < (dir > 0 ? steps : -steps); i++) {
        input_emit_short(pubsub, dir > 0 ? InputKeyDown : InputKeyUp, ++(*sequence_counter));
    }
}

/* --- target_input interface --- */

void target_input_init(void) {
    pot_init();

    /* BOOT button (GPIO0, active low): Ok short / Back long */
    button_init_gpio((gpio_num_t)BOARD_PIN_BUTTON_BOOT, true);
    button_init_state(&boot_btn, (gpio_num_t)BOARD_PIN_BUTTON_BOOT, true);

    /* Dedicated Back button (GPIO3, active low) */
    button_init_gpio((gpio_num_t)BOARD_PIN_BUTTON_KEY, true);
    button_init_state(&key_btn, (gpio_num_t)BOARD_PIN_BUTTON_KEY, true);

#ifdef BOARD_PIN_BUTTON_2
    button_init_gpio((gpio_num_t)BOARD_PIN_BUTTON_2, true);
    button_init_state(&btn2, (gpio_num_t)BOARD_PIN_BUTTON_2, true);
#endif
#ifdef BOARD_PIN_BUTTON_3
    button_init_gpio((gpio_num_t)BOARD_PIN_BUTTON_3, true);
    button_init_state(&btn3, (gpio_num_t)BOARD_PIN_BUTTON_3, true);
#endif

    FURI_LOG_I(TAG, "Potentiometer + buttons input initialized");
}

void target_input_poll(FuriPubSub* pubsub, uint32_t* sequence_counter) {
    uint32_t now = furi_get_tick();
    uint32_t long_press_ticks = furi_ms_to_ticks(INPUT_LONG_PRESS_MS);
    uint32_t repeat_ticks = furi_ms_to_ticks(INPUT_REPEAT_MS);

    /* Navigation pot: CW (rising wiper) = Down, CCW = Up */
    pot_poll(pubsub, sequence_counter);

    /* BOOT: short = Ok, long = Back */
    button_poll(
        &boot_btn, pubsub, InputKeyOk, InputKeyBack,
        now, long_press_ticks, repeat_ticks, sequence_counter);

    /* KEY: dedicated Back */
    button_poll(
        &key_btn, pubsub, InputKeyBack, InputKeyBack,
        now, long_press_ticks, repeat_ticks, sequence_counter);

#ifdef BOARD_PIN_BUTTON_2
    button_poll(
        &btn2, pubsub, InputKeyLeft, InputKeyLeft,
        now, long_press_ticks, repeat_ticks, sequence_counter);
#endif
#ifdef BOARD_PIN_BUTTON_3
    button_poll(
        &btn3, pubsub, InputKeyRight, InputKeyRight,
        now, long_press_ticks, repeat_ticks, sequence_counter);
#endif
}