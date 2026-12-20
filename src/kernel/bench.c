
#include "kernel.h"
#define N 50000
#define SZ 8192
static u32 rounds;
static uptr a_sp, b_sp, ret_sp;
static u8 raw_a[2048], raw_b[2048], src[SZ], dst[SZ];
static volatile int ping, pong;
static volatile u64 sink;
static u64 stamp(void) {
    u32 lo, hi;
    __asm__ volatile("lfence; rdtsc; lfence" : "=a"(lo), "=d"(hi)::"memory");
    return ((u64)hi << 32) | lo;
}
static u64 ns(u64 c) { return c * 1000000ULL / clock_khz; }
static void fiber_a(void) {
    for (u32 i = 0; i < rounds; i++) arch_context_switch(&a_sp, b_sp);
    arch_context_switch(&a_sp, ret_sp);
    for (;;) __asm__ volatile("pause");
}
static void fiber_b(void) {
    for (u32 i = 0; i < rounds; i++) arch_context_switch(&b_sp, a_sp);
    for (;;) __asm__ volatile("pause");
}
static void sched_peer(void *p) {
    (void)p;
    for (u32 i = 0; i < rounds; i++) schedule();
}
static void sem_peer(void *p) {
    (void)p;
    for (u32 i = 0; i < rounds; i++) {
        sem_wait(&ping);
        sem_post(&pong);
    }
    sem_wait(&ping);
}
static void alloc_case(usize n) {
    void *p[32] = {0};
    u64 a = stamp();
    for (u32 i = 0; i < N; i++) {
        u32 s = i & 31;
        kfree(p[s]);
        p[s] = kmalloc(n);
    }
    u64 c = stamp() - a;
    for (int i = 0; i < 32; i++) kfree(p[i]);
    klog("  alloc %-4u: %llu ns malloc+free\n", (unsigned)n, (unsigned long long)(ns(c) / N));
}
static void alloc_mix(void) {
    void *p[32] = {0};
    u64 a = stamp();
    for (u32 i = 0; i < N; i++) {
        u32 s = i & 31;
        kfree(p[s]);
        p[s] = kmalloc(16 + (i & 127) * 16);
    }
    u64 c = stamp() - a;
    for (int i = 0; i < 32; i++) kfree(p[i]);
    klog("  alloc mix: %llu ns malloc+free\n", (unsigned long long)(ns(c) / N));
}
void kbench(void *arg) {
    u64 a, b, c, x = 0, raw, sched, sem;
    int tid;
    usize used, freeb, blocks;
    (void)arg;
    rounds = N;
    sched = raw = 0;
    klog("kernel bench (%u iterations, %llu MHz)\n", (unsigned)N, (unsigned long long)(clock_khz / 1000));
    a = stamp();
    for (u32 i = 0; i < N; i++) x += stamp();
    b = stamp();
    sink = x;
    klog("  TSC read: %llu cycles\n", (unsigned long long)((b - a) / N));
    a = stamp();
    for (u32 i = 0; i < N; i++) {
        u64 f = irq_save();
        irq_restore(f);
    }
    c = stamp() - a;
    klog("  IRQ guard: %llu cycles/pair (IF=0)\n", (unsigned long long)(c / N));
    arch_context_init(&a_sp, (uptr)(raw_a + sizeof raw_a), fiber_a);
    arch_context_init(&b_sp, (uptr)(raw_b + sizeof raw_b), fiber_b);
    a = stamp();
    arch_context_switch(&ret_sp, a_sp);
    c = stamp() - a;
    raw = c / (2ULL * N);
    klog("  raw ctx: %llu cycles/switch (%llu ns)\n", (unsigned long long)raw, (unsigned long long)ns(raw));
    tid = thread_create(sched_peer, 0);
    if (tid > 0) {
        a = stamp();
        for (u32 i = 0; i < N; i++) schedule();
        c = stamp() - a;
        sched = c / (2ULL * N);
        schedule();
        thread_join(tid);
        klog("  schedule: %llu cycles/switch (+%llu)\n", (unsigned long long)sched,
             (unsigned long long)(sched > raw ? sched - raw : 0));
    }
    ping = pong = 0;
    tid = thread_create(sem_peer, 0);
    if (tid > 0) {
        a = stamp();
        for (u32 i = 0; i < N; i++) {
            sem_post(&ping);
            sem_wait(&pong);
        }
        c = stamp() - a;
        sem = c / (2ULL * N);
        sem_post(&ping);
        schedule();
        thread_join(tid);
        klog("  sem handoff: %llu cycles/switch (+%llu)\n", (unsigned long long)sem,
             (unsigned long long)(sem > sched ? sem - sched : 0));
    }
    for (int i = 0; i < SZ; i++) src[i] = (u8)i;
    a = stamp();
    for (int i = 0; i < 256; i++) memcpy(dst, src, SZ);
    c = stamp() - a;
    sink += dst[17];
    klog("  memcpy: %llu MiB/s\n", (unsigned long long)(((u64)SZ * 256 * clock_khz / c) >> 10));
    a = stamp();
    for (int i = 0; i < 256; i++) memset(dst, i, SZ);
    c = stamp() - a;
    sink += dst[17];
    klog("  memset: %llu MiB/s\n", (unsigned long long)(((u64)SZ * 256 * clock_khz / c) >> 10));
    alloc_case(16);
    alloc_case(32);
    alloc_case(64);
    alloc_case(256);
    alloc_case(1024);
    alloc_case(4096);
    alloc_mix();
    {
        void *p = kmalloc(16);
        a = stamp();
        for (u32 i = 0; i < N; i++) {
            void *q = krealloc(p, 16 + ((i & 127) * 16));
            if (!q) break;
            p = q;
        }
        c = stamp() - a;
        kfree(p);
        klog("  realloc: %llu ns/op\n", (unsigned long long)(ns(c) / N));
    }
    {
        a = stamp();
        for (u32 i = 0; i < N; i++) {
            void *p = kapi_table.malloc(32);
            kapi_table.free(p);
        }
        c = stamp() - a;
        klog("  KAPI malloc/free: %llu ns/pair\n", (unsigned long long)(ns(c) / N));
    }
    heap_stats(&used, &freeb, &blocks);
    klog("  heap: %u KiB used, %u KiB free, %u blocks\n", (u32)(used >> 10), (u32)(freeb >> 10), (u32)blocks);
}
