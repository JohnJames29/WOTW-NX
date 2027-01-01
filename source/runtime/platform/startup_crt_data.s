.section .rodata.startup_crt,"a",%progbits
.balign 16
.global tj_startup_crt_begin
.global tj_startup_crt_end
.hidden tj_startup_crt_begin
.hidden tj_startup_crt_end
tj_startup_crt_begin:
.incbin "assets/startup/startup.bin"
tj_startup_crt_end:
.section .note.GNU-stack,"",%progbits
