/* Preserve the loader ABI and run only a diagnostic before the SDK entry. */
.text
.global pkgmgr_install_entry
.type pkgmgr_install_entry, @function
pkgmgr_install_entry:
    mov %rsp, %r11
    and $-16, %rsp
    sub $16, %rsp
    mov %r11, 0(%rsp)
    mov %rdi, 8(%rsp)
    call install_helper_boot_trace
    mov 8(%rsp), %rdi
    mov 0(%rsp), %rsp
    jmp _start
.size pkgmgr_install_entry, .-pkgmgr_install_entry

/* Normalize FreeBSD carry-flag errors without requiring libc errno/TLS.
 * Only the three-argument open/write/close calls above use this wrapper. */
.global install_boot_syscall
.type install_boot_syscall, @function
install_boot_syscall:
    sub $8, %rsp
    call __crt_syscall
    lea 8(%rsp), %rsp
    jnc 1f
    mov $-1, %rax
1:  ret
.size install_boot_syscall, .-install_boot_syscall
