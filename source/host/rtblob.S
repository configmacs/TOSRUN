/* rtblob.S --- the archive of C code for programs that tos build makes. */
    .section .rodata
    .globl rt_archive, rt_archive_end
    .balign 16
rt_archive:
    .incbin "build/rt.a"
rt_archive_end:
    .byte 0
    .section .note.GNU-stack,"",@progbits
