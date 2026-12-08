/**
 * @file  syscalls.c
 * @brief newlib-nano 系统调用桩：消除 libnosys 的 "not implemented" 链接警告。
 *
 * 本工程的控制台输出走 USB CDC 的 usb_printf()，不使用 stdout/stdin
 * 文件接口；但 vsnprintf / sscanf 会让 newlib 引用 _close / _lseek /
 * _read / _write。没有强符号时，--specs=nosys.specs 提供的弱桩会在链接
 * 阶段打印 "warning: _xxx is not implemented and will always fail"。
 *
 * 这里给出最小实现：_write 接受并丢弃（返回长度），其余返回对应错误。
 * 需要标准 printf 时再把 _write 接到 USB CDC。
 */
#include <errno.h>
#include <sys/types.h>

/**
 * @brief 关闭文件：本平台没有文件系统，恒失败。
 */
int _close(int fd)
{
    (void)fd;
    errno = EBADF;
    return -1;
}

/**
 * @brief 文件定位：本平台没有文件系统，恒失败。
 */
int _lseek(int fd, off_t offset, int whence)
{
    (void)fd;
    (void)offset;
    (void)whence;
    errno = ESPIPE;
    return -1;
}

/**
 * @brief 读取：没有 stdin 后端，恒失败。
 */
int _read(int fd, char *buffer, int length)
{
    (void)fd;
    (void)buffer;
    (void)length;
    errno = EBADF;
    return -1;
}

/**
 * @brief 写入：没有 stdout 后端，接受并丢弃，避免 newlib 报错。
 */
int _write(int fd, const char *buffer, int length)
{
    (void)fd;
    (void)buffer;
    return length;
}