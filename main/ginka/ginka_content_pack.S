/* Aligned, immutable package for in-place BGRA reads. */
.section .rodata.ginka_content_pack,"a"
.balign 4
.global _binary_ginka_dev_r1_pack_start
.global _binary_ginka_dev_r1_pack_end
_binary_ginka_dev_r1_pack_start:
    .incbin GINKA_PACK_PATH
_binary_ginka_dev_r1_pack_end:
