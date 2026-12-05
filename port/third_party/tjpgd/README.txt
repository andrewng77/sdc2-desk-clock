TJpgDec R0.03 (C)ChaN, 2021, as shipped in espressif/idf-extra-components esp_jpeg 1.3.2 (commit d9d4f733b893): tjpgd.c and tjpgd.h are
byte-identical to esp_jpeg/tjpgd/ at that commit. tjpgdcnf.h is our own file (replaces esp_jpeg's sdkconfig-driven one).
Licence of tjpgd.c/tjpgd.h: ChaN's own terms, in the header of tjpgd.c ("No restriction on use ... Redistributions of source code must
retain the above copyright notice."). LICENSE-esp_jpeg-APACHE2 is the esp_jpeg component's Apache-2.0 licence (that component's own
files are not vendored here; it is kept because the copy came through esp_jpeg).
