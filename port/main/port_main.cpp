// Runs upstream setup()/loop() in one task, started at the very end of app_main (after the safety net is armed).
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_task_wdt.h"
#include "main_api.h"
#include "model.h"   // modelAwakeWithoutHost (patch 0013)

void setup();
void loop();
void dc_clock12_begin();   // platform_idf.cpp
void dc_token_begin();     // platform_idf.cpp: the token's second copy in NVS (patch 0022)
void dc_ntp_tick();        // platform_idf.cpp: rotates the single SNTP slot while the clock has no date
// dc_wifi_apply_tick is declared in main_api.h (main.c): applies credentials saved by the setup page

static TaskHandle_t fw;

// Watched by the task WDT (15 s, panic): fed once per loop() and inside delay()/yield(), so a task blocked on a semaphore or
// queue panics and the reset feeds the crash counter in main.c.
static void fw_task(void *) {
    esp_task_wdt_add(nullptr);
    modelAwakeWithoutHost(true);   // no computer has to be attached for this clock to stay awake (patch 0013)
    dc_clock12_begin();
    dc_token_begin();
    setup();
    for (;;) { esp_task_wdt_reset(); loop(); dc_ntp_tick(); dc_wifi_apply_tick(); vTaskDelay(1); }
}

extern "C" uint32_t dc_fw_stack_free_min(void) { return fw ? uint32_t(uxTaskGetStackHighWaterMark(fw)) * sizeof(StackType_t) : 0; }

// 8 KB: the firmware's handlers (JSON parsing, string building) and glyph row buffers all run on this stack.
extern "C" void port_start(void) { xTaskCreate(fw_task, "fw", 8192, nullptr, 3, &fw); }
