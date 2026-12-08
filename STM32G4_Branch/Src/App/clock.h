/**
 * @file  clock.h
 * @brief 秒级时钟页接口（局部刷新 + 残影控制）。
 *
 * 局刷使用 HanshowClock 的 29 字节局部 LUT + 0xC7 序列，2026-12-07 在本机
 * 目视验证通过（单次约 0.5 s）。clock_start() 会先做一次 baseline 全刷
 * （约 6.5 s），之后 clock_poll() 每秒推送一次局刷；内容每分钟横向偏移
 * 1 像素分散磨损，每 10 分钟全刷一次清除残影。
 */
#ifndef CLOCK_H
#define CLOCK_H

#include <stdint.h>

void clock_start(int hh, int mm, int ss);
void clock_stop(void);
uint8_t clock_running(void);
void clock_poll(void);

/* 诊断信息：已完成的秒刷新次数、最近一次刷新耗时、当前显示的时间。 */
uint32_t clock_ticks(void);
uint32_t clock_last_flush_ms(void);
void clock_now(int *hh, int *mm, int *ss);

#endif /* CLOCK_H */