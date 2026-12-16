; verifica cmp, je e jne
start:
    mov rax, 5
    mov rbx, 5
    cmp rax, rbx
    je equal

    mov rax, 60
    mov rdi, 1
    syscall

equal:
    mov rax, 60
    mov rdi, 0
    syscall
