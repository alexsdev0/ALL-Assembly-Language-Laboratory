; verifica che mov possa impostare tutti gli otto registri supportati
start:
    mov rax, 60
    mov rbx, 0
    mov rcx, 1
    mov rdx, 2
    mov rsp, 0
    mov rbp, 0
    mov rsi, 0
    mov rdi, 0
    syscall
