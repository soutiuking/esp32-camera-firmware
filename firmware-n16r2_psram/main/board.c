#include "board.h"
#include "sdkconfig.h"
#include "driver/gpio.h"
#include "driver/ledc.h"
#include "esp_check.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_psram.h"

#if CONFIG_CAMERA_BOARD_N16R8_DRAM && CONFIG_SPIRAM
#error "Original N16R8 PCB: PSRAM must be disabled before using LCD GPIO35/36/37"
#endif
#if CONFIG_CAMERA_BOARD_N16R2_PSRAM && (!CONFIG_SPIRAM || !CONFIG_SPIRAM_MODE_QUAD)
#error "N16R2 profile requires Quad SPI PSRAM"
#endif

static const char *TAG = "board";

const char *board_profile_name(void)
{
#if CONFIG_CAMERA_BOARD_N16R2_PSRAM
    return "N16R2 / 2MB Quad PSRAM";
#else
    return "N16R8 / PSRAM OFF / experimental";
#endif
}

static unsigned s_brightness[] = {20, 20};
static int s_last_duty[] = {-1,-1};
void board_led_levels(int a, int b)
{ s_brightness[0] = a < 0 ? 0 : a > 100 ? 100 : a; s_brightness[1] = b < 0 ? 0 : b > 100 ? 100 : b; }
static void led_set(int index, bool on)
{
    unsigned duty = on ? (s_brightness[index] * 1023 + 50) / 100 : 0;
    if (s_last_duty[index] == (int)duty) { return; }
    ledc_channel_t channel = index ? LEDC_CHANNEL_2 : LEDC_CHANNEL_1;
    ledc_set_duty(LEDC_LOW_SPEED_MODE, channel, duty);
    ledc_update_duty(LEDC_LOW_SPEED_MODE, channel);
    s_last_duty[index] = duty;
}
void board_led_ready(bool on) { led_set(0, on); }
void board_led_write(bool on) { led_set(1, on); }

esp_err_t board_init(void)
{
#if CONFIG_CAMERA_BOARD_N16R8_DRAM
    ESP_RETURN_ON_FALSE(heap_caps_get_total_size(MALLOC_CAP_SPIRAM) == 0, ESP_ERR_INVALID_STATE,
                        TAG, "PSRAM must not be active with this LCD wiring");
    // GPIO26 is the INTERNAL PSRAM /CS, not a PCB connector pin. Keep the
    // unused memory deselected while GPIO35/36/37 drive the LCD.
    ESP_RETURN_ON_ERROR(gpio_set_level(GPIO_NUM_26, 1), TAG, "PSRAM deselect");
    ESP_RETURN_ON_ERROR(gpio_set_direction(GPIO_NUM_26, GPIO_MODE_OUTPUT), TAG, "PSRAM CS");
    ESP_LOGW(TAG, "Experimental reuse of PSRAM pins: validate cold boot and LCD on hardware");
#else
    ESP_RETURN_ON_FALSE(esp_psram_is_initialized() && esp_psram_get_size() == 2 * 1024 * 1024,
                        ESP_ERR_INVALID_STATE, TAG, "Expected 2 MB PSRAM on an N16R2 module");
#endif
    const uint64_t leds = (1ULL << BOARD_LED_READY) | (1ULL << BOARD_LED_WRITE);
    gpio_set_level(BOARD_LED_READY, 1);
    gpio_set_level(BOARD_LED_WRITE, 1);
    const gpio_config_t outputs = {.pin_bit_mask = leds, .mode = GPIO_MODE_OUTPUT};
    ESP_RETURN_ON_ERROR(gpio_config(&outputs), TAG, "LED GPIO");
    // Camera XCLK uses timer0/channel0. LEDs use timer1/channels1,2.
    const ledc_timer_config_t pwm = {.speed_mode=LEDC_LOW_SPEED_MODE,
        .duty_resolution=LEDC_TIMER_10_BIT,.timer_num=LEDC_TIMER_1,
        .freq_hz=5000,.clk_cfg=LEDC_AUTO_CLK};
    ESP_RETURN_ON_ERROR(ledc_timer_config(&pwm), TAG, "LED PWM timer");
    for (int i = 0; i < 2; ++i) {
        const ledc_channel_config_t channel = {.gpio_num=i ? BOARD_LED_WRITE : BOARD_LED_READY,
            .speed_mode=LEDC_LOW_SPEED_MODE,.channel=i ? LEDC_CHANNEL_2 : LEDC_CHANNEL_1,
            .timer_sel=LEDC_TIMER_1,.duty=0,.flags.output_invert=1};
        ESP_RETURN_ON_ERROR(ledc_channel_config(&channel), TAG, "LED PWM channel");
    }
    const gpio_config_t button = {
        .pin_bit_mask = (1ULL << BOARD_KEY1) | (1ULL << BOARD_KEY2) |
                        (1ULL << BOARD_KEY3) | (1ULL << BOARD_KEY4),
        .mode = GPIO_MODE_INPUT, .pull_up_en = GPIO_PULLUP_ENABLE,
    };
    ESP_RETURN_ON_ERROR(gpio_config(&button), TAG, "Photo button GPIO");
    ESP_LOGI(TAG, "%s; internal free=%u largest=%u", board_profile_name(),
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT),
             (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
    return ESP_OK;
}
