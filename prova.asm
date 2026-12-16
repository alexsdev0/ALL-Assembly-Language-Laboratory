; ALL Studio: nuovo programma (Linux ELF64 x86-64)
; F7 assembla · Ctrl+/ commenta

start:
    mov rax, 60      ; sys_exit
    mov rdi, 0       ; exit status
    syscall
