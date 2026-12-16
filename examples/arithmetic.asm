; somma due valori e termina con exit status zero
start:
    mov rax, 20
    mov rbx, 22
    add rax, rbx
    cmp rax, 42
    jne fail
    mov rax, 60
    mov rdi, 0
    syscall
fail:
    mov rax, 60
    mov rdi, 1
    syscall
