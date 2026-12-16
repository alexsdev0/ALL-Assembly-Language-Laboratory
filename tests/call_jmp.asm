; verifica call, ret e jmp con relocation su label locali
start:
    call target
    jmp done

target:
    ret

done:
    mov rax, 60
    mov rdi, 0
    syscall
