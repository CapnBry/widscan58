/* GPL-3.0-or-later. */
#include <stddef.h>

#include "board.h"

#if BOARD_C5
#include "esp_log.h"
#include "esp_partition.h"
#include "esp_rom_crc.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char TAG[] = "hw";
hw_t g_hw;

void hw_load(void) {
    const esp_partition_t *p = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, "board");
    const size_t head = offsetof(hw_t, name);
    if (p && esp_partition_read(p, 0, &g_hw, sizeof(g_hw)) == ESP_OK && g_hw.magic == HW_MAGIC &&
        g_hw.crc == esp_rom_crc32_le(0, (const uint8_t *)&g_hw + head, sizeof(g_hw) - head))
        return;
    for (;;) {
        ESP_LOGE(TAG, "no board configuration: flash this board's preset or PlatformIO env");
        vTaskDelay(pdMS_TO_TICKS(5000));
    }
}
#endif /* BOARD_C5 */
