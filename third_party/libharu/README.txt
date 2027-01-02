libHaru 2.4.6 (https://github.com/libharu/libharu, the zlib licence), as it is published but for the changes below, without what is not used here: the
fonts and encodings for Chinese, Japanese and Korean, PNG through libpng (src/documents/Picture.cpp reads those) and the demos.
include/zlib.h and include/hpdf_config.h are Strata's: they have it use miniz in place of zlib.

Changed by Strata, each looked at in tests/documents/HaruTests.cpp:
- hpdf_encoder_utf.c, hpdf_page_operator.c: a text's codes are kept in the file's own memory, and none left is an error, not a crash.
- hpdf_page_operator.c, hpdf_pages.c: a state of the page that could not be written, and every one still kept with "q", is given back.
- hpdf_dict.c: an entry gets its value before it is in the list, so none is ever without; a key is cut at the length it has room for.
- hpdf_font_cid.c: the width of a text stops at the largest number instead of beginning again at nothing.
- hpdf_streams.c: nothing is written past 2 GB, as places in a file are signed numbers of 32 bits.
- hpdf_fontdef_tt.c: a letter one past the end of the font's table has no shape.
