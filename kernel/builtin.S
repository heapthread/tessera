/* Apps embedded in the image (M6): hello is offered in the launcher even without an SD card, testapp is used by the kernel self-test. */
    .section .rodata
    .balign 4
    .global builtin_hello_start, builtin_hello_end, builtin_testapp_start, builtin_testapp_end
builtin_hello_start:
    .incbin "build/apps/hello.elf"
builtin_hello_end:
    .balign 4
builtin_testapp_start:
    .incbin "build/apps/testapp.elf"
builtin_testapp_end:
