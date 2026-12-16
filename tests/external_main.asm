; modulo principale che importa un simbolo definito in un altro oggetto
.extern increment

start:
    mov rdi, 41
    call increment
    mov rax, 60
    syscall
