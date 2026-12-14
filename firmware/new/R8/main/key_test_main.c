#include "sdkconfig.h"
#include "board.h"
#include "display.h"
#include "key_test_render.h"
#include "ui_pixels.h"
#include "driver/gpio.h"
#include "esp_check.h"
#include "esp_heap_caps.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

static const char *TAG="key_test";
static const int s_pins[]={BOARD_KEY1,BOARD_KEY2,BOARD_KEY3,BOARD_KEY4};
static QueueHandle_t s_updates;
static void read_levels(int levels[4])
{for(unsigned i=0;i<4;++i)levels[i]=gpio_get_level(s_pins[i]);}
static uint32_t milliseconds(void){return (uint32_t)(esp_timer_get_time()/1000);}

static void sample_keys(void *unused)
{
    (void)unused;
    int levels[4];read_levels(levels);
    key_test_model_t model;key_test_init(&model,levels,milliseconds());
    xQueueOverwrite(s_updates,&model);
    TickType_t next=xTaskGetTickCount();
    for(;;) {
        vTaskDelayUntil(&next,pdMS_TO_TICKS(5));
        read_levels(levels);
        if(!key_test_sample(&model,levels,milliseconds()))continue;
        xQueueOverwrite(s_updates,&model);
    }
}

void app_main(void)
{
    // Do not call board_init(): it also enables LED PWM. Peripheral supplies
    // remain physically connected; release digital lines without starting them.
    const int idle[]={BOARD_CAM_SDA,BOARD_CAM_SCL,BOARD_CAM_VSYNC,BOARD_CAM_HREF,
        BOARD_CAM_XCLK,BOARD_CAM_PCLK,BOARD_CAM_D0,BOARD_CAM_D1,BOARD_CAM_D2,BOARD_CAM_D3,
        BOARD_CAM_D4,BOARD_CAM_D5,BOARD_CAM_D6,BOARD_CAM_D7,
        BOARD_SD_CMD,BOARD_SD_CLK,BOARD_SD_D0,BOARD_LED_READY,BOARD_LED_WRITE};
    gpio_config_t input={0};input.mode=GPIO_MODE_INPUT;
    for(unsigned i=0;i<sizeof(idle)/sizeof(idle[0]);++i)input.pin_bit_mask|=1ULL<<idle[i];
    ESP_ERROR_CHECK(gpio_config(&input));
    input.pin_bit_mask=0;input.pull_up_en=GPIO_PULLUP_ENABLE;
    for(unsigned i=0;i<4;++i)input.pin_bit_mask|=1ULL<<s_pins[i];
    ESP_ERROR_CHECK(gpio_config(&input));
    ESP_ERROR_CHECK(display_init());
    ESP_ERROR_CHECK(display_backlight(true));
    gpio_dump_io_configuration(stdout,input.pin_bit_mask);
    ESP_LOGI(TAG,"ISOLATED KEY TEST: LCD + input polling; camera/SD/Wi-Fi/NVS/LED PWM not started");
    ESP_LOGI(TAG,"A=normal app press (5ms); T=30ms press+release after initial release; PASS proves observed input cycle only");
    s_updates=xQueueCreate(1,sizeof(key_test_model_t));
    ESP_ERROR_CHECK(s_updates?ESP_OK:ESP_ERR_NO_MEM);
    ESP_ERROR_CHECK(xTaskCreatePinnedToCore(sample_keys,"key_sample",4096,NULL,5,NULL,1)==pdPASS?ESP_OK:ESP_ERR_NO_MEM);
#if CONFIG_CAMERA_LCD_ST7735
    const int width=160,height=128;
#else
    const int width=320,height=240;
#endif
    uint16_t *pixels=heap_caps_malloc(width*4*2,MALLOC_CAP_INTERNAL|MALLOC_CAP_DMA);
    uint8_t *mask=heap_caps_malloc(width*4,MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT);
    ESP_ERROR_CHECK(pixels && mask?ESP_OK:ESP_ERR_NO_MEM);
    for(;;) {
        key_test_model_t model;
        if(xQueueReceive(s_updates,&model,portMAX_DELAY)!=pdTRUE)continue;
        // UART output belongs to the slow display loop, never the sampler.
        for(unsigned i=0;i<4;++i) {
            const key_test_key_t *key=&model.keys[i];
            ESP_LOGI(TAG,"K%u GPIO%d RAW=%u ST=%u APP=%lu TEST=%lu EDGES=%lu STATUS=%d",
                     i+1,s_pins[i],key->raw,key->stable,(unsigned long)key->app_presses,
                     (unsigned long)key->test_cycles,(unsigned long)key->raw_edges,key->status);
        }
        key_test_view_t view={.model=&model,.compact=width==160};
        ESP_ERROR_CHECK(display_frame_begin());
        for(int y=0;y<height;y+=4) {
            ui_paint_region(width,y,4,pixels,mask,key_test_render,&view);
            for(int i=0;i<width*4;++i){uint16_t c=pixels[i];pixels[i]=(c>>8)|(c<<8);}
            ESP_ERROR_CHECK(display_draw_native(0,y,width,4,pixels));
        }
        ESP_ERROR_CHECK(display_frame_end(true));
        // LCD rendering never blocks the independent 5ms sampler.
        vTaskDelay(pdMS_TO_TICKS(100));
    }
}
