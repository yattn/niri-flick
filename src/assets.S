.section .rodata
.balign 16
.global data_start, data_end, notices_start, notices_end
data_start:
.incbin "data/connection.lz4"
.incbin "data/dictionary.lz4.0"
.incbin "data/dictionary.lz4.1"
.incbin "data/glyphs.lz4"
data_end:
notices_start:
.incbin "NOTICES.txt"
notices_end:
.section .note.GNU-stack,"",@progbits
