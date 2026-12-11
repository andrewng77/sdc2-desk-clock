// What main.c (safety net, Wi-Fi, NVS counters) and the C++ backends (platform_idf.cpp, web_idf.cpp) share.
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"
#include "safety_core.h"
#ifdef __cplusplus
extern "C" {
#endif
struct httpd_req;
bool dc_nvs_ok(void);                       // nvs_flash_init succeeded: persistence available (else everything runs from RAM)
bool dc_sta_ip(void);                       // the station has an IP address right now
int dc_rssi(void);                          // STA signal in dBm, 0 when not associated
uint32_t dc_ip(void);                       // STA IPv4 address, first octet in the low byte (0 = none)
bool dc_paired(void);                       // a computer has completed /api/pair (NVS flag "paired")
void dc_set_paired(void);
void dc_http_seen(void);                    // the firmware answered a request with a 2xx (part of "kept")
bool dc_ap_up(void);                        // the rescue AP is up right now
void dc_setup_code_make(uint32_t rnd, char out[7]);      // dc_pure.cpp
const char *dc_setup_code(void);            // 6-char code shown on screen while the AP is up; "" when there is none
bool dc_wifi_save(const char *ssid, const char *pass);   // store credentials from the setup page and ask for them to be applied
uint8_t dc_join_fail(void);                 // why the last join attempt failed: 0 none, 1 not found, 2 needs WPA3, 3 password, 4 other
void dc_setup_code_bad(void);               // a wrong code was submitted: remake it after a few, so it cannot be ground down
void dc_wifi_apply_tick(void);              // port_main.cpp calls this from the FIRMWARE task: applies a pending save
const char *dc_wifi_scan_json(void);         // GET /setup/scan, httpd's task: [{"s":ssid,"r":rssi,"e":encrypted}], <=12, bounded blocking (main.c)
esp_err_t dc_safety(struct httpd_req *r);   // /safety/status | revert (| flash, developer builds only) (main.c)
bool dc_token_ready(void);                  // web_idf.cpp: the firmware has loaded (or made) the device token
bool dc_token_ok(struct httpd_req *r);      // web_idf.cpp: X-Clock-Token header equals the device token (only when dc_token_ready)
bool dc_from_ap(struct httpd_req *r);       // web_idf.cpp: the peer is a client of the rescue AP (192.168.4.0/24) while it is up
void dc_httpd_start(void);                  // web_idf.cpp: httpd + /safety/* up before the firmware task exists
uint32_t dc_fw_stack_free_min(void);        // port_main.cpp: fw task stack high-water mark, bytes still free at the lowest point
sc_reset_class_t dc_rst_class(int esp_reason);   // dc_pure.cpp
#ifdef DC_DEV_BUILD
bool dc_parse_num(const char *s, uint32_t *out);   // dc_pure.cpp
#endif
#ifdef __cplusplus
}
#endif
