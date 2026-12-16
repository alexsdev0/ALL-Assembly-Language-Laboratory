; verifica add/sub tra registri e con immediati, compresi i negativi
start:
    mov rax, 10
    add rax, 5
    sub rax, 3
    mov rbx, 12
    cmp rax, rbx
    jne fail

    add rax, -12
    mov rbx, 0
    cmp rax, rbx
    jne fail

    mov rax, 60
    mov rdi, 0
    syscall

fail:
    mov rax, 60
    mov rdi, 1
    syscall
