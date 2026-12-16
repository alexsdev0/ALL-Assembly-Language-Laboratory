; modulo principale: importa increment dal modulo helper
.extern increment

start:
    mov rdi, 41
    call increment
    mov rax, 60
    syscall
