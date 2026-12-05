// Runs upstream setup()/loop() in one task, started at the very end of app_main (after the safety net is armed).
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_task_wdt.h"
#include "main_api.h"

void setup();
void dc_clock12_begin();   // platform_idf.cpp
void loop();

static TaskHandle_t fw;

// Watched by the task WDT (15 s, panic): fed once per loop() and inside delay()/yield(), so a task blocked on a semaphore or
// queue panics and the reset feeds the crash counter in main.c.
static void fw_task(void *) {
    esp_task_wdt_add(nullptr);
    dc_clock12_begin();
    setup();
    for (;;) { esp_task_wdt_reset(); loop(); vTaskDelay(1); }
}

extern "C" uint32_t dc_fw_stack_free_min(void) { return fw ? uint32_t(uxTaskGetStackHighWaterMark(fw)) * sizeof(StackType_t) : 0; }

// 8 KB: the firmware's handlers (JSON parsing, string building) and glyph row buffers all run on this stack.
extern "C" void port_start(void) { xTaskCreate(fw_task, "fw", 8192, nullptr, 3, &fw); }
