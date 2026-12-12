/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_LINUX_BITOPS_H
#define _LKPI_LINUX_BITOPS_H
#include <linux/types.h>
#include <linux/bits.h>
#include <linux/typecheck.h>
#include <linux/atomic.h>

#define BITS_PER_TYPE(type)	(sizeof(type) * 8)
#define BITS_PER_BYTE		8
#define BITS_TO_LONGS(nr)	(((nr) + BITS_PER_LONG - 1) / BITS_PER_LONG)
#define BITS_TO_U64(nr)		(((nr) + 63) / 64)
#define BITS_TO_U32(nr)		(((nr) + 31) / 32)
#define BITS_TO_BYTES(nr)	(((nr) + 7) / 8)

#define __lkpi_word(nr, addr)	(((volatile unsigned long *)(addr)) + BIT_WORD(nr))
static inline void set_bit(long nr, volatile unsigned long *addr)
{ __atomic_fetch_or(__lkpi_word(nr, addr), BIT_MASK(nr), __ATOMIC_RELAXED); }
static inline void clear_bit(long nr, volatile unsigned long *addr)
{ __atomic_fetch_and(__lkpi_word(nr, addr), ~BIT_MASK(nr), __ATOMIC_RELAXED); }
static inline void clear_bit_unlock(long nr, volatile unsigned long *addr)
{ __atomic_fetch_and(__lkpi_word(nr, addr), ~BIT_MASK(nr), __ATOMIC_RELEASE); }
static inline void change_bit(long nr, volatile unsigned long *addr)
{ __atomic_fetch_xor(__lkpi_word(nr, addr), BIT_MASK(nr), __ATOMIC_RELAXED); }
static inline bool test_and_set_bit(long nr, volatile unsigned long *addr)
{ return (__atomic_fetch_or(__lkpi_word(nr, addr), BIT_MASK(nr), __ATOMIC_SEQ_CST) & BIT_MASK(nr)) != 0; }
static inline bool test_and_set_bit_lock(long nr, volatile unsigned long *addr)
{ return (__atomic_fetch_or(__lkpi_word(nr, addr), BIT_MASK(nr), __ATOMIC_ACQUIRE) & BIT_MASK(nr)) != 0; }
static inline bool test_and_clear_bit(long nr, volatile unsigned long *addr)
{ return (__atomic_fetch_and(__lkpi_word(nr, addr), ~BIT_MASK(nr), __ATOMIC_SEQ_CST) & BIT_MASK(nr)) != 0; }
static inline bool test_and_change_bit(long nr, volatile unsigned long *addr)
{ return (__atomic_fetch_xor(__lkpi_word(nr, addr), BIT_MASK(nr), __ATOMIC_SEQ_CST) & BIT_MASK(nr)) != 0; }
static inline void __set_bit(long nr, volatile unsigned long *addr) { *__lkpi_word(nr, addr) |= BIT_MASK(nr); }
static inline void __clear_bit(long nr, volatile unsigned long *addr) { *__lkpi_word(nr, addr) &= ~BIT_MASK(nr); }
static inline void __change_bit(long nr, volatile unsigned long *addr) { *__lkpi_word(nr, addr) ^= BIT_MASK(nr); }
static inline bool __test_and_set_bit(long nr, volatile unsigned long *addr)
{ bool o = (*__lkpi_word(nr, addr) & BIT_MASK(nr)) != 0; __set_bit(nr, addr); return o; }
static inline bool __test_and_clear_bit(long nr, volatile unsigned long *addr)
{ bool o = (*__lkpi_word(nr, addr) & BIT_MASK(nr)) != 0; __clear_bit(nr, addr); return o; }
static inline bool test_bit(long nr, const volatile unsigned long *addr)
{ return 1UL & (__atomic_load_n(addr + BIT_WORD(nr), __ATOMIC_RELAXED) >> (nr & (BITS_PER_LONG - 1))); }
#define test_bit_acquire(nr, addr) ({ bool __b = test_bit(nr, addr); smp_rmb(); __b; })
#define assign_bit(nr, addr, value) ((value) ? set_bit((nr), (addr)) : clear_bit((nr), (addr)))
#define __assign_bit(nr, addr, value) ((value) ? __set_bit((nr), (addr)) : __clear_bit((nr), (addr)))

static inline int ffs(int x) { return __builtin_ffs(x); }
static inline int fls(unsigned int x) { return x ? 32 - __builtin_clz(x) : 0; }
static inline int fls64(u64 x) { return x ? 64 - __builtin_clzll(x) : 0; }
static inline unsigned int fls_long(unsigned long l) { return fls64(l); }
static inline unsigned long __ffs(unsigned long w) { return __builtin_ctzl(w); }
static inline unsigned long __fls(unsigned long w) { return 63 - __builtin_clzl(w); }
static inline unsigned long __ffs64(u64 w) { return __builtin_ctzll(w); }
#define ffz(x) __ffs(~(x))
static inline unsigned int hweight8(unsigned int w) { return __builtin_popcount(w & 0xff); }
static inline unsigned int hweight16(unsigned int w) { return __builtin_popcount(w & 0xffff); }
static inline unsigned int hweight32(unsigned int w) { return __builtin_popcount(w); }
static inline unsigned long hweight64(u64 w) { return __builtin_popcountll(w); }
static inline unsigned long hweight_long(unsigned long w) { return __builtin_popcountl(w); }
static inline u32 rol32(u32 w, unsigned int s) { return (w << (s & 31)) | (w >> ((-s) & 31)); }
static inline u32 ror32(u32 w, unsigned int s) { return (w >> (s & 31)) | (w << ((-s) & 31)); }
static inline u64 rol64(u64 w, unsigned int s) { return (w << (s & 63)) | (w >> ((-s) & 63)); }
static inline u64 ror64(u64 w, unsigned int s) { return (w >> (s & 63)) | (w << ((-s) & 63)); }
static inline s32 sign_extend32(u32 value, int index) { u8 shift = 31 - index; return (s32)(value << shift) >> shift; }
static inline s64 sign_extend64(u64 value, int index) { u8 shift = 63 - index; return (s64)(value << shift) >> shift; }
static inline int get_count_order(unsigned int count) { if (count == 0) return -1; return fls(--count); }
static inline int get_count_order_long(unsigned long l) { if (l == 0UL) return -1; return (int)fls_long(--l); }
#define __const_hweight32(w) __builtin_popcount(w)
#define __const_hweight64(w) __builtin_popcountll(w)

unsigned long _find_next_bit(const unsigned long *addr, unsigned long size, unsigned long offset, bool invert);
static inline unsigned long find_next_bit(const unsigned long *addr, unsigned long size, unsigned long offset)
{ return _find_next_bit(addr, size, offset, false); }
static inline unsigned long find_next_zero_bit(const unsigned long *addr, unsigned long size, unsigned long offset)
{ return _find_next_bit(addr, size, offset, true); }
static inline unsigned long find_first_bit(const unsigned long *addr, unsigned long size)
{ return _find_next_bit(addr, size, 0, false); }
static inline unsigned long find_first_zero_bit(const unsigned long *addr, unsigned long size)
{ return _find_next_bit(addr, size, 0, true); }
unsigned long find_last_bit(const unsigned long *addr, unsigned long size);
#define for_each_set_bit(bit, addr, size) \
	for ((bit) = 0; (bit) = find_next_bit((addr), (size), (bit)), (bit) < (size); (bit)++)
#define for_each_set_bit_from(bit, addr, size) \
	for (; (bit) = find_next_bit((addr), (size), (bit)), (bit) < (size); (bit)++)
#define for_each_clear_bit(bit, addr, size) \
	for ((bit) = 0; (bit) = find_next_zero_bit((addr), (size), (bit)), (bit) < (size); (bit)++)
#endif
