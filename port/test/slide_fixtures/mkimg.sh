#!/bin/sh
# Generated test pictures (make.sh) packed into a LittleFS image shaped like the stock "spiffs" partition: usage mkimg.sh OUTDIR
# -> OUTDIR/root (the tree), OUTDIR/photos.img (2.5 MB, 4096-byte blocks). The image tool links lfs WITHOUT LFS_READONLY and is built
# here, in its own binary: the firmware's read-only lfs is never linked with it.
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
LFS=$HERE/../../third_party/littlefs
sh "$HERE/make.sh" "$1"
gcc -O1 -w -I"$LFS" "$HERE/../slide_mklfs.c" "$LFS/lfs.c" "$LFS/lfs_util.c" -o "$1/mklfs"
"$1/mklfs" "$1/photos.img" "$1/root"
