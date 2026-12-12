/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_LINUX_ATOMIC_H
#define _LKPI_LINUX_ATOMIC_H

#include <linux/types.h>
#include <linux/compiler.h>
#include <asm/barrier.h>

#define xchg(p, v)		__atomic_exchange_n((p), (v), __ATOMIC_SEQ_CST)
#define xchg_relaxed(p, v)	__atomic_exchange_n((p), (v), __ATOMIC_RELAXED)
#define xchg_acquire(p, v)	__atomic_exchange_n((p), (v), __ATOMIC_ACQUIRE)
#define xchg_release(p, v)	__atomic_exchange_n((p), (v), __ATOMIC_RELEASE)
#define __lkpi_cmpxchg(p, o, n, mo) ({ \
	__typeof__(*(p)) __o = (o); \
	__atomic_compare_exchange_n((p), &__o, (n), 0, mo, __ATOMIC_RELAXED); \
	__o; })
#define cmpxchg(p, o, n)	__lkpi_cmpxchg(p, o, n, __ATOMIC_SEQ_CST)
#define cmpxchg_relaxed(p, o, n) __lkpi_cmpxchg(p, o, n, __ATOMIC_RELAXED)
#define cmpxchg_acquire(p, o, n) __lkpi_cmpxchg(p, o, n, __ATOMIC_ACQUIRE)
#define cmpxchg_release(p, o, n) __lkpi_cmpxchg(p, o, n, __ATOMIC_RELEASE)
#define cmpxchg64(p, o, n)	cmpxchg(p, o, n)
#define cmpxchg64_relaxed(p, o, n) cmpxchg_relaxed(p, o, n)
#define cmpxchg_local(p, o, n)	cmpxchg(p, o, n)
#define try_cmpxchg(p, po, n) \
	__atomic_compare_exchange_n((p), (po), (n), 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST)
#define try_cmpxchg_relaxed(p, po, n) \
	__atomic_compare_exchange_n((p), (po), (n), 0, __ATOMIC_RELAXED, __ATOMIC_RELAXED)
#define try_cmpxchg_acquire(p, po, n) \
	__atomic_compare_exchange_n((p), (po), (n), 0, __ATOMIC_ACQUIRE, __ATOMIC_ACQUIRE)
#define try_cmpxchg_release(p, po, n) \
	__atomic_compare_exchange_n((p), (po), (n), 0, __ATOMIC_RELEASE, __ATOMIC_RELAXED)

#define ATOMIC_INIT(i)		{ (i) }
#define ATOMIC64_INIT(i)	{ (i) }
#define ATOMIC_LONG_INIT(i)	{ (i) }

#define LKPI_ATOMIC_OPS(pfx, atype, ctype) \
static inline ctype pfx##_read(const atype *v) { return __atomic_load_n(&v->counter, __ATOMIC_RELAXED); } \
static inline ctype pfx##_read_acquire(const atype *v) { return __atomic_load_n(&v->counter, __ATOMIC_ACQUIRE); } \
static inline void pfx##_set(atype *v, ctype i) { __atomic_store_n(&v->counter, i, __ATOMIC_RELAXED); } \
static inline void pfx##_set_release(atype *v, ctype i) { __atomic_store_n(&v->counter, i, __ATOMIC_RELEASE); } \
static inline void pfx##_add(ctype i, atype *v) { __atomic_fetch_add(&v->counter, i, __ATOMIC_RELAXED); } \
static inline void pfx##_sub(ctype i, atype *v) { __atomic_fetch_sub(&v->counter, i, __ATOMIC_RELAXED); } \
static inline void pfx##_inc(atype *v) { pfx##_add(1, v); } \
static inline void pfx##_dec(atype *v) { pfx##_sub(1, v); } \
static inline void pfx##_or(ctype i, atype *v) { __atomic_fetch_or(&v->counter, i, __ATOMIC_RELAXED); } \
static inline void pfx##_and(ctype i, atype *v) { __atomic_fetch_and(&v->counter, i, __ATOMIC_RELAXED); } \
static inline void pfx##_andnot(ctype i, atype *v) { __atomic_fetch_and(&v->counter, ~i, __ATOMIC_RELAXED); } \
static inline ctype pfx##_add_return(ctype i, atype *v) { return __atomic_add_fetch(&v->counter, i, __ATOMIC_SEQ_CST); } \
static inline ctype pfx##_sub_return(ctype i, atype *v) { return __atomic_sub_fetch(&v->counter, i, __ATOMIC_SEQ_CST); } \
static inline ctype pfx##_add_return_relaxed(ctype i, atype *v) { return __atomic_add_fetch(&v->counter, i, __ATOMIC_RELAXED); } \
static inline ctype pfx##_inc_return(atype *v) { return pfx##_add_return(1, v); } \
static inline ctype pfx##_dec_return(atype *v) { return pfx##_sub_return(1, v); } \
static inline ctype pfx##_inc_return_relaxed(atype *v) { return pfx##_add_return_relaxed(1, v); } \
static inline ctype pfx##_fetch_add(ctype i, atype *v) { return __atomic_fetch_add(&v->counter, i, __ATOMIC_SEQ_CST); } \
static inline ctype pfx##_fetch_add_relaxed(ctype i, atype *v) { return __atomic_fetch_add(&v->counter, i, __ATOMIC_RELAXED); } \
static inline ctype pfx##_fetch_sub(ctype i, atype *v) { return __atomic_fetch_sub(&v->counter, i, __ATOMIC_SEQ_CST); } \
static inline ctype pfx##_fetch_sub_release(ctype i, atype *v) { return __atomic_fetch_sub(&v->counter, i, __ATOMIC_RELEASE); } \
static inline ctype pfx##_fetch_inc(atype *v) { return pfx##_fetch_add(1, v); } \
static inline ctype pfx##_fetch_dec(atype *v) { return pfx##_fetch_sub(1, v); } \
static inline ctype pfx##_fetch_or(ctype i, atype *v) { return __atomic_fetch_or(&v->counter, i, __ATOMIC_SEQ_CST); } \
static inline ctype pfx##_fetch_and(ctype i, atype *v) { return __atomic_fetch_and(&v->counter, i, __ATOMIC_SEQ_CST); } \
static inline ctype pfx##_fetch_andnot(ctype i, atype *v) { return __atomic_fetch_and(&v->counter, ~i, __ATOMIC_SEQ_CST); } \
static inline ctype pfx##_xchg(atype *v, ctype i) { return __atomic_exchange_n(&v->counter, i, __ATOMIC_SEQ_CST); } \
static inline ctype pfx##_cmpxchg(atype *v, ctype o, ctype n) { \
	__atomic_compare_exchange_n(&v->counter, &o, n, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST); return o; } \
static inline ctype pfx##_cmpxchg_relaxed(atype *v, ctype o, ctype n) { \
	__atomic_compare_exchange_n(&v->counter, &o, n, 0, __ATOMIC_RELAXED, __ATOMIC_RELAXED); return o; } \
static inline bool pfx##_try_cmpxchg(atype *v, ctype *o, ctype n) { \
	return __atomic_compare_exchange_n(&v->counter, o, n, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST); } \
static inline bool pfx##_try_cmpxchg_relaxed(atype *v, ctype *o, ctype n) { \
	return __atomic_compare_exchange_n(&v->counter, o, n, 0, __ATOMIC_RELAXED, __ATOMIC_RELAXED); } \
static inline bool pfx##_try_cmpxchg_acquire(atype *v, ctype *o, ctype n) { \
	return __atomic_compare_exchange_n(&v->counter, o, n, 0, __ATOMIC_ACQUIRE, __ATOMIC_ACQUIRE); } \
static inline bool pfx##_try_cmpxchg_release(atype *v, ctype *o, ctype n) { \
	return __atomic_compare_exchange_n(&v->counter, o, n, 0, __ATOMIC_RELEASE, __ATOMIC_RELAXED); } \
static inline bool pfx##_dec_and_test(atype *v) { return pfx##_dec_return(v) == 0; } \
static inline bool pfx##_inc_and_test(atype *v) { return pfx##_inc_return(v) == 0; } \
static inline bool pfx##_sub_and_test(ctype i, atype *v) { return pfx##_sub_return(i, v) == 0; } \
static inline bool pfx##_add_negative(ctype i, atype *v) { return pfx##_add_return(i, v) < 0; } \
static inline ctype pfx##_fetch_add_unless(atype *v, ctype a, ctype u) { \
	ctype c = pfx##_read(v); \
	do { if (c == u) break; } while (!pfx##_try_cmpxchg(v, &c, c + a)); \
	return c; } \
static inline bool pfx##_add_unless(atype *v, ctype a, ctype u) { return pfx##_fetch_add_unless(v, a, u) != u; } \
static inline bool pfx##_inc_not_zero(atype *v) { return pfx##_add_unless(v, 1, 0); } \
static inline ctype pfx##_dec_if_positive(atype *v) { \
	ctype c = pfx##_read(v), d; \
	do { d = c - 1; if (d < 0) break; } while (!pfx##_try_cmpxchg(v, &c, d)); \
	return d; } \
static inline bool pfx##_dec_unless_positive(atype *v) { \
	ctype c = pfx##_read(v); \
	do { if (c > 0) return false; } while (!pfx##_try_cmpxchg(v, &c, c - 1)); \
	return true; }

LKPI_ATOMIC_OPS(atomic, atomic_t, int)
LKPI_ATOMIC_OPS(atomic64, atomic64_t, s64)
LKPI_ATOMIC_OPS(atomic_long, atomic_long_t, long)

#define atomic_cond_read_relaxed(v, c)	smp_cond_load_relaxed(&(v)->counter, (c))
#define atomic_cond_read_acquire(v, c)	smp_cond_load_acquire(&(v)->counter, (c))
#endif
