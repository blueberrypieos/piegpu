/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_ASM_BARRIER_H
#define _LKPI_ASM_BARRIER_H
#define mb()		__asm__ __volatile__("dsb sy" : : : "memory")
#define rmb()		__asm__ __volatile__("dsb ld" : : : "memory")
#define wmb()		__asm__ __volatile__("dsb st" : : : "memory")
#define dma_mb()	__asm__ __volatile__("dmb osh" : : : "memory")
#define dma_rmb()	__asm__ __volatile__("dmb oshld" : : : "memory")
#define dma_wmb()	__asm__ __volatile__("dmb oshst" : : : "memory")
#define smp_mb()	__asm__ __volatile__("dmb ish" : : : "memory")
#define smp_rmb()	__asm__ __volatile__("dmb ishld" : : : "memory")
#define smp_wmb()	__asm__ __volatile__("dmb ishst" : : : "memory")
#define __smp_mb()	smp_mb()
#define smp_mb__before_atomic()	smp_mb()
#define smp_mb__after_atomic()	smp_mb()
#define smp_mb__after_spinlock() smp_mb()
#define smp_store_mb(var, value) do { WRITE_ONCE(var, value); smp_mb(); } while (0)
#define smp_load_acquire(p) __atomic_load_n((p), __ATOMIC_ACQUIRE)
#define smp_store_release(p, v) __atomic_store_n((p), (v), __ATOMIC_RELEASE)
#define smp_acquire__after_ctrl_dep() smp_rmb()
#define smp_cond_load_relaxed(ptr, cond_expr) ({ \
	typeof(ptr) __PTR = (ptr); \
	__unqual_scalar_typeof(*ptr) VAL; \
	for (;;) { VAL = READ_ONCE(*__PTR); if (cond_expr) break; __asm__ __volatile__("yield"); } \
	(typeof(*ptr))VAL; })
#define smp_cond_load_acquire(ptr, cond_expr) ({ \
	__unqual_scalar_typeof(*ptr) _val = smp_cond_load_relaxed(ptr, cond_expr); smp_rmb(); (typeof(*ptr))_val; })
#define virt_mb()	smp_mb()
#define virt_wmb()	smp_wmb()
#define virt_rmb()	smp_rmb()
#define barrier_nospec() do { } while (0)
#endif
