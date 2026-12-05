/* TJpgDec configuration for the DeskClock port (replaces esp_jpeg's sdkconfig-driven one: no CONFIG_JD_* in sdkconfig). */
#pragma once
#define JD_SZBUF        512   /* stream input buffer, taken from the work pool */
#define JD_FORMAT       1     /* RGB565 */
#define JD_USE_SCALE    0
#define JD_TBLCLIP      0
#define JD_FASTDECODE   0     /* basic: no huffman lookup tables, smallest RAM and code */
#define JD_DEFAULT_HUFFMAN 0
/* the ESP32 ROMs export jd_prepare/jd_decomp of an older JDEC layout: keep ours distinct from them */
#define jd_prepare esp_jpeg_jd_prepare
#define jd_decomp  esp_jpeg_jd_decomp
