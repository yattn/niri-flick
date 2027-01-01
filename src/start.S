.text
.global _start
_start:
    xor %ebp,%ebp
    mov (%rsp),%rdi
    lea 8(%rsp),%rsi
    lea 16(%rsp,%rdi,8),%rdx
    and $-16,%rsp
    call app
    mov %eax,%edi
    mov $231,%eax
    syscall
    ud2
.section .note.GNU-stack,"",@progbits
