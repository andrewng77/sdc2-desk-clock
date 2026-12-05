// ESP-IDF backend of the stock photo partition (port/slide/slide_part.h): the "spiffs" data partition, read only (esp_partition_read
// is the only partition call this file makes: nothing here can write or erase).
#include "slide_part.h"
#include "esp_partition.h"

static const esp_partition_t *part;

bool slidePartOpen(void) {
    if (!part) part = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_SPIFFS, "spiffs");
    return part != nullptr;
}
uint32_t slidePartSize(void) { return part ? part->size : 0; }
bool slidePartRead(uint32_t off, void *buf, uint32_t n) {
    return part && off <= part->size && n <= part->size - off && esp_partition_read(part, off, buf, n) == ESP_OK;
}
