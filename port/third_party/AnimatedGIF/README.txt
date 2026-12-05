bitbank2/AnimatedGIF @ bbe834c (Apache-2.0); src files unmodified except gif.inl, three guarded lines marked "DeskClock:" (all found by fuzzing
corrupt files under ASan/UBSan, see port/test/test_slide_media): the LZW minimum code size is limited to 8 (cGIFBits has 9 entries), a frame
must lie inside the canvas, and DecodeLZW stops when the compressed data has run out (it used to read past the end of its buffer).
Licence: Apache-2.0, full text in LICENSE (copied from the same commit). The upstream repository has no NOTICE file at bbe834c, so
there is no NOTICE text to pass on. gif.inl carries a "MODIFIED FILE" header (Apache-2.0 section 4(b)).
