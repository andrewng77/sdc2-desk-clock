#!/bin/sh
# Test pictures for the slideshow, generated with ImageMagick (nothing is committed, no real photos): usage make.sh OUTDIR
# OUTDIR/root/photo/*  and  OUTDIR/root/photo_config.json  (the tree mklfs copies into a LittleFS image), plus OUTDIR/*.src files.
set -e
O=$1
P=$O/root/photo
rm -rf "$O"; mkdir -p "$P"
IM=convert
# asymmetric test pattern (orientation is visible): colour bars on top, a triangle at the top left, a white arrow bottom right
pattern() {  # file seed-colour
    $IM -size 240x240 gradient:"$2"-black \
        -fill red -draw "rectangle 0,0 59,23" -fill lime -draw "rectangle 60,0 119,23" -fill blue -draw "rectangle 120,0 179,23" -fill yellow -draw "rectangle 180,0 239,23" \
        -fill white -draw "polygon 8,60 8,110 58,60" \
        -fill none -stroke white -strokewidth 3 -draw "circle 120,130 120,190" -stroke none \
        -fill white -draw "polygon 170,215 220,215 195,185" -draw "rectangle 187,215 203,235" \
        "$1"
}
# baseline 4:2:0 with the usual JFIF APP0 (what the stock photos are)
pattern "$O/a.png" gold; $IM "$O/a.png" -sampling-factor 4:2:0 -interlace None -quality 85 "$P/a_pattern.jpg"
pattern "$O/f.png" cyan; $IM "$O/f.png" -sampling-factor 4:2:0 -interlace None -quality 85 "$P/f_unlisted.jpg"
$IM "$O/a.png" -sampling-factor 4:2:0 -interlace JPEG -quality 85 "$P/d_progressive.jpg"
$IM "$O/a.png" -sampling-factor 4:2:0 -interlace None -quality 85 "$P/e_disabled.jpg"
$IM "$O/a.png" -resize 320x240! -sampling-factor 4:2:0 -interlace None "$P/g_wrongsize.jpg"
# spaceman-like: disposal 2, every frame self-contained (a ball on a gradient)
for i in 0 1 2 3 4 5; do
    x=$((30 + i * 36))
    $IM -size 240x240 gradient:navy-purple -fill orange -draw "circle $x,120 $x,160" -fill white -draw "polygon 8,60 8,110 58,60" "$O/s$i.png"
done
$IM -delay 30 -dispose Background $(for i in 0 1 2 3 4 5; do echo "$O/s$i.png"; done) -loop 0 "$P/b_spaceman.gif"
# like-like: disposal 1 (none) with transparency over a full first frame: a small thing changes
$IM -size 240x240 gradient:green-black -fill white -draw "polygon 8,60 8,110 58,60" "$O/l0.png"
for i in 1 2 3 4; do
    r=$((10 + i * 12))
    $IM "$O/l0.png" -fill red -draw "circle 150,140 $((150 + r)),140" "$O/l$i.png"
done
$IM -delay 25 $(for i in 0 1 2 3 4; do echo "$O/l$i.png"; done) -layers OptimizeTransparency -loop 0 "$P/c_like.gif"
# not supported: disposal 3 (restore previous), and a 100x100 canvas
$IM -delay 20 -dispose Previous "$O/s0.png" "$O/s2.png" "$O/s4.png" "$P/h_dispose3.gif"
$IM -size 100x100 gradient:red-blue -delay 20 "$P/i_small.gif"
echo '{"a_pattern.jpg":true,"b_spaceman.gif":true,"c_like.gif":true,"d_progressive.jpg":true,"e_disabled.jpg":false,"g_wrongsize.jpg":true,"h_dispose3.gif":true,"i_small.gif":true}' > "$O/root/photo_config.json"
rm -f "$O"/*.png
