; verifica and, or, xor e not
start:
    mov rax, 15
    mov rbx, 7
    and rax, rbx

    mov rcx, 7
    cmp rax, rcx
    jne fail

    or rax, rbx
    xor rax, rbx
    not rax
    add rax, 1

    mov rdx, 0
    cmp rax, rdx
    jne fail

    mov rax, 60
    mov rdi, 0
    syscall

fail:
    mov rax, 60
    mov rdi, 1
    syscall
