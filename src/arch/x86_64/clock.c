#include "io.h"
/* PIT, TSC calibration, periodic timer ticks, and CMOS RTC wall clock. */
u64 tick_count;
extern u64 clock_khz;

inline u64 clock_counter(void) {
    u32 lo, hi;
    __asm__ volatile("rdtsc" : "=a"(lo), "=d"(hi));
    return ((u64)hi << 32) | lo;
}

/* calibrate the TSC against PIT channel 2 (20 ms one-shot) */
static void tsc_calibrate(void) {
    u8 v = inb(0x61);
    outb(0x61, v & 0xFC);
    outb(0x43, 0xB0);
    outb(0x42, 23864 & 0xFF);
    outb(0x42, 23864 >> 8);
    outb(0x61, (v & 0xFC) | 1);
    u64 t0 = clock_counter();
    for (long i = 0; i < 50000000 && !(inb(0x61) & 0x20); i++);
    u64 t1 = clock_counter();
    outb(0x61, v);
    u64 khz = (t1 - t0) / 20;
    if (khz > 100000) clock_khz = khz;
}

void clock_init(void) {
    /* PIT ch0: 100 Hz rate generator */
    outb(0x43, 0x34);
    outb(0x40, 11932 & 0xFF);
    outb(0x40, 11932 >> 8);
    tsc_calibrate();
}

/* CMOS RTC (MC146818) -> Unix epoch seconds, cached on first read */
static u64 rtc_boot_sec, rtc_boot_ms;
static int rtc_ready;

static u8 cmos_rd(u8 reg) {
    outb(0x70, reg);
    return inb(0x71);
}

static u8 bcd2bin(u8 v) { return (u8)((v & 0x0F) + ((v >> 4) * 10)); }

static u64 days_from_civil(int y, int m, int d) {
    y -= m <= 2;
    int era = (y >= 0 ? y : y - 399) / 400;
    unsigned yoe = (unsigned)(y - era * 400);
    unsigned doy = (153 * (unsigned)(m + (m > 2 ? -3 : 9)) + 2) / 5 + (unsigned)d - 1;
    unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return (u64)((long long)era * 146097LL + (long long)doe - 719468LL);
}

u64 unix_time(void) {
    if (!rtc_ready) {
        u8 sec, min, hr, day, mon, yr, regb;
        while (cmos_rd(0x0A) & 0x80);
        sec = cmos_rd(0x00);
        min = cmos_rd(0x02);
        hr = cmos_rd(0x04);
        day = cmos_rd(0x07);
        mon = cmos_rd(0x08);
        yr = cmos_rd(0x09);
        regb = cmos_rd(0x0B);
        if (!(regb & 0x04)) {
            sec = bcd2bin(sec);
            min = bcd2bin(min);
            hr = (u8)((hr & 0x80) | bcd2bin(hr & 0x7F));
            day = bcd2bin(day);
            mon = bcd2bin(mon);
            yr = bcd2bin(yr);
        }
        if (!(regb & 0x02) && (hr & 0x80)) hr = (u8)(((hr & 0x7F) + 12) % 24);
        int year = 2000 + (int)yr;
        rtc_boot_sec = days_from_civil(year, mon, day) * 86400ULL + (u64)hr * 3600ULL + (u64)min * 60ULL + sec;
        rtc_boot_ms = uptime_ms();
        rtc_ready = 1;
    }
    return rtc_boot_sec + (uptime_ms() - rtc_boot_ms) / 1000ULL;
}

static u32 mux_subtick = 100;

void timer_tick(void) {
    tick_count++;
    if (--mux_subtick == 0) {
        mux_subtick = 100;
        mux_tick();
    }
}