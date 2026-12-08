.intel_syntax noprefix
.section .rdata
.section .bss
.align 8
kmy_globals:
.zero 16
.text
.globl main
# entry to function 1
block0_f1:
    push rbp
    mov rbp, rsp
    sub rsp, 32
    mov [rbp-8], rdx
    mov rax, [rbp-8]
    mov [rbp-32], rax
    mov rax, [rbp-32]
    mov [rbp-16], rax
    mov rcx, [rbp-16]
    mov rax, [rcx]
    mov [rbp-24], rax
    mov rax, [rbp-24]
    mov rsp, rbp
    pop rbp
    ret


# entry to function 2
block0_f2:
    push rbp
    mov rbp, rsp
    sub rsp, 112
    mov [rbp-8], rcx
    mov rax, [rbp-8]
    mov rax, [rax]
    mov [rbp-16], rax
    mov rax, 3
    mov [rbp-24], rax
    mov rax, [rbp-24]
    mov [rbp-96], rax
    mov rax, 42
    mov [rbp-32], rax
    mov rax, [rbp-32]
    mov [rbp-104], rax
    lea rax, [rbp-104]
    mov [rbp-40], rax
    mov rax, [rbp-40]
    mov [rbp-112], rax
    mov rax, [rip + kmy_globals + 0]
    mov [rbp-48], rax
    mov rax, [rbp-112]
    mov [rbp-56], rax
    mov rax, [rbp-48]
    sub rsp, 32
    mov rcx, [rax+8]
    mov rdx, [rbp-56]
    mov r11, [rax]
    call r11
    add rsp, 32
    mov [rbp-64], rax
    mov rcx, [rbp-64]
    sub rsp, 32
    call kmy_print_int
    add rsp, 32
    mov rax, [rip + kmy_globals + 0]
    mov [rbp-72], rax
    lea rax, [rbp-96]
    mov [rbp-80], rax
    mov rax, [rbp-72]
    sub rsp, 32
    mov rcx, [rax+8]
    mov rdx, [rbp-80]
    mov r11, [rax]
    call r11
    add rsp, 32
    mov [rbp-88], rax
    mov rcx, [rbp-88]
    sub rsp, 32
    call kmy_print_int
    add rsp, 32
    mov rsp, rbp
    pop rbp
    ret


# entry to function 0
# also the entry function 'main'
main: 
    push rbp
    mov rbp, rsp
    sub rsp, 80
    mov rcx, 1
    mov rdx, 8
    sub rsp, 32
    call calloc
    add rsp, 32
    mov [rbp-8], rax
    lea rax, [rip + block0_f1]
    mov [rbp-48], rax
    mov rcx, 1
    mov rdx, 16
    sub rsp, 32
    call calloc
    add rsp, 32
    mov [rbp-16], rax
    mov rax, [rbp-48]
    mov rcx, [rbp-16]
    mov [rcx], rax
    mov rax, [rbp-8]
    mov rcx, [rbp-16]
    mov [rcx+8], rax
    mov rax, [rbp-16]
    mov [rip + kmy_globals + 0], rax
    lea rax, [rip + block0_f2]
    mov [rbp-56], rax
    mov rcx, 1
    mov rdx, 16
    sub rsp, 32
    call calloc
    add rsp, 32
    mov [rbp-24], rax
    mov rax, [rbp-56]
    mov rcx, [rbp-24]
    mov [rcx], rax
    mov rax, [rbp-8]
    mov rcx, [rbp-24]
    mov [rcx+8], rax
    mov rax, [rbp-24]
    mov [rip + kmy_globals + 8], rax
    mov rax, [rip + kmy_globals + 8]
    mov [rbp-32], rax
    mov rax, [rbp-32]
    sub rsp, 32
    mov rcx, [rax+8]
    mov r11, [rax]
    call r11
    add rsp, 32
    mov [rbp-40], rax
    mov eax, 0
    mov rsp, rbp
    pop rbp
    ret


