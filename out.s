.intel_syntax noprefix
.section .rdata
.section .bss
.align 8
kmy_globals:
.zero 24
.text
.globl main
# entry to function 2
block0_f2:
    push rbp
    mov rbp, rsp
    sub rsp, 16
    mov [rbp-8], rdx
    mov rsp, rbp
    pop rbp
    ret


# entry to function 1
block0_f1:
    push rbp
    mov rbp, rsp
    sub rsp, 16
    mov [rbp-8], rdx
    mov [rbp-16], r8
    mov rax, [rbp-16]
    mov rcx, [rbp-8]
    mov [rcx], rax
    mov rax, [rbp-8]
    mov rsp, rbp
    pop rbp
    ret


# entry to function 3
block0_f3:
    push rbp
    mov rbp, rsp
    sub rsp, 32
    mov rax, 1
    mov [rbp-8], rax
    lea rax, [rbp-8]
    mov [rbp-16], rax
    mov rax, 2
    mov [rbp-24], rax
    mov rcx, [rbp-16]
    mov rax, [rcx]
    mov [rbp-32], rax
    mov rcx, [rbp-32]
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
    sub rsp, 176
    mov rax, 0
    mov [rbp-16], rax
    lea rax, [rip + block0_f3]
    mov [rbp-160], rax
    mov rcx, 1
    mov rdx, 16
    sub rsp, 32
    call calloc
    add rsp, 32
    mov [rbp-8], rax
    mov rax, [rbp-160]
    mov rcx, [rbp-8]
    mov [rcx], rax
    mov rax, [rbp-16]
    mov rcx, [rbp-8]
    mov [rcx+8], rax
    mov rax, [rbp-8]
    mov [rip + kmy_globals + 16], rax
    mov rcx, 8
    xor rdx, rdx
    sub rsp, 32
    call kmy_rc_alloc
    add rsp, 32
    mov [rbp-24], rax
    mov rax, 0
    mov [rbp-40], rax
    lea rax, [rip + block0_f2]
    mov [rbp-168], rax
    mov rcx, 1
    mov rdx, 16
    sub rsp, 32
    call calloc
    add rsp, 32
    mov [rbp-32], rax
    mov rax, [rbp-168]
    mov rcx, [rbp-32]
    mov [rcx], rax
    mov rax, [rbp-40]
    mov rcx, [rbp-32]
    mov [rcx+8], rax
    mov rax, [rbp-32]
    sub rsp, 32
    mov rcx, [rax+8]
    mov rdx, [rbp-24]
    mov r11, [rax]
    call r11
    add rsp, 32
    mov [rbp-48], rax
    mov rax, 0
    mov [rbp-64], rax
    lea rax, [rip + block0_f1]
    mov [rbp-176], rax
    mov rcx, 1
    mov rdx, 16
    sub rsp, 32
    call calloc
    add rsp, 32
    mov [rbp-56], rax
    mov rax, [rbp-176]
    mov rcx, [rbp-56]
    mov [rcx], rax
    mov rax, [rbp-64]
    mov rcx, [rbp-56]
    mov [rcx+8], rax
    mov rax, 0
    mov [rbp-72], rax
    mov rax, [rbp-56]
    sub rsp, 32
    mov rcx, [rax+8]
    mov rdx, [rbp-24]
    mov r8, [rbp-72]
    mov r11, [rax]
    call r11
    add rsp, 32
    mov [rbp-80], rax
    mov rax, [rbp-80]
    mov [rip + kmy_globals + 0], rax
    mov rax, [rip + kmy_globals + 0]
    mov [rbp-88], rax
    mov rcx, [rbp-88]
    sub rsp, 32
    call kmy_rc_retain
    add rsp, 32
    mov rax, [rbp-88]
    mov [rip + kmy_globals + 8], rax
    mov rax, [rip + kmy_globals + 8]
    mov [rbp-96], rax
    mov rax, 42
    mov [rbp-104], rax
    mov rax, [rbp-104]
    mov rcx, [rbp-96]
    mov [rcx], rax
    mov rax, [rip + kmy_globals + 0]
    mov [rbp-112], rax
    mov rax, [rbp-112]
    mov rax, [rax]
    mov [rbp-120], rax
    mov rcx, [rbp-120]
    sub rsp, 32
    call kmy_print_int
    add rsp, 32
    mov rax, [rip + kmy_globals + 16]
    mov [rbp-128], rax
    mov rax, [rbp-128]
    sub rsp, 32
    mov rcx, [rax+8]
    mov r11, [rax]
    call r11
    add rsp, 32
    mov [rbp-136], rax
    mov rax, [rip + kmy_globals + 8]
    mov [rbp-144], rax
    mov rcx, [rbp-144]
    sub rsp, 32
    call kmy_rc_release
    add rsp, 32
    mov rax, [rip + kmy_globals + 0]
    mov [rbp-152], rax
    mov rcx, [rbp-152]
    sub rsp, 32
    call kmy_rc_release
    add rsp, 32
    mov eax, 0
    mov rsp, rbp
    pop rbp
    ret


