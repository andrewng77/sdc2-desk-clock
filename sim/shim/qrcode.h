// Stand-in for third_party/QRCode (this directory is first on the include path): the Wi-Fi setup screen is not part of
// this build, so a QR code is never drawn. Only what upstream's screens.cpp names; qrcode_initText fails, drawQr returns.
#pragma once
#include <stdint.h>
enum { ECC_LOW = 0 };
struct QRCode { uint8_t size; };
#define qrcode_getBufferSize(v) (1)
int qrcode_initText(QRCode *, uint8_t *, uint8_t, uint8_t, const char *);
inline bool qrcode_getModule(QRCode *, uint8_t, uint8_t) { return false; }
