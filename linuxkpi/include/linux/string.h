/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_LINUX_STRING_H
#define _LKPI_LINUX_STRING_H
#include <linux/types.h>
#include <linux/compiler.h>
#include <linux/stddef.h>
#include <linux/err.h>
#include <linux/overflow.h>
#include <linux/stdarg.h>
#include <linux/gfp_types.h>

void *memcpy(void *, const void *, size_t);
void *memmove(void *, const void *, size_t);
void *memset(void *, int, size_t);
int memcmp(const void *, const void *, size_t);
void *memchr(const void *, int, size_t);
size_t strlen(const char *);
size_t strnlen(const char *, size_t);
int strcmp(const char *, const char *);
int strncmp(const char *, const char *, size_t);
char *strncpy(char *, const char *, size_t);
size_t strlcpy(char *, const char *, size_t);
size_t strlcat(char *, const char *, size_t);
char *strncat(char *, const char *, size_t);
char *strchr(const char *, int);
char *strrchr(const char *, int);
char *strsep(char **, const char *);
int strcasecmp(const char *, const char *);
int strncasecmp(const char *, const char *, size_t);

char *strcpy(char *, const char *);
char *strcat(char *, const char *);
char *strstr(const char *, const char *);
char *strnstr(const char *, const char *, size_t);
char *strchrnul(const char *, int);
char *strnchr(const char *, size_t, int);
char *strpbrk(const char *, const char *);
size_t strspn(const char *, const char *);
size_t strcspn(const char *, const char *);
ssize_t sized_strscpy(char *, const char *, size_t);
#define __strscpy0(dst, src, ...) sized_strscpy(dst, src, sizeof(dst))
#define __strscpy1(dst, src, size) sized_strscpy(dst, src, size)
#define strscpy(dst, src, ...) \
	CONCATENATE(__strscpy, COUNT_ARGS(__VA_ARGS__))(dst, src, __VA_ARGS__)
ssize_t strscpy_pad(char *, const char *, size_t);
char *skip_spaces(const char *);
char *strim(char *);
static inline char *strstrip(char *s) { return strim(s); }
char *strreplace(char *s, char old, char new);
void *memchr_inv(const void *s, int c, size_t n);
void *memscan(void *addr, int c, size_t size);
int match_string(const char * const *array, size_t n, const char *string);
#define sysfs_match_string(_a, _s) match_string(_a, ARRAY_SIZE(_a), _s)
bool sysfs_streq(const char *s1, const char *s2);
char *kstrdup(const char *s, gfp_t gfp) __malloc;
const char *kstrdup_const(const char *s, gfp_t gfp);
void kfree_const(const void *x);
char *kstrndup(const char *s, size_t len, gfp_t gfp);
void *kmemdup(const void *src, size_t len, gfp_t gfp);
#define kmemdup_noprof kmemdup
#define kvmemdup kmemdup
void *kmemdup_array(const void *src, size_t count, size_t element_size, gfp_t gfp);
char *kmemdup_nul(const char *s, size_t len, gfp_t gfp);
void *memdup_user(const void __user *, size_t);
void *vmemdup_user(const void __user *, size_t);
void *memdup_user_nul(const void __user *, size_t);
void *memdup_array_user(const void __user *src, size_t n, size_t size);
char *strndup_user(const char __user *, long);
static inline size_t str_has_prefix(const char *str, const char *prefix)
{ size_t len = strlen(prefix); return strncmp(str, prefix, len) == 0 ? len : 0; }
static inline bool strstarts(const char *str, const char *prefix)
{ return strncmp(str, prefix, strlen(prefix)) == 0; }
static inline void memset32(u32 *s, u32 v, size_t n) { while (n--) *s++ = v; }
static inline void memset16(u16 *s, u16 v, size_t n) { while (n--) *s++ = v; }
static inline void memset64(u64 *s, u64 v, size_t n) { while (n--) *s++ = v; }
#include <linux/string_choices.h>
static inline bool mem_is_zero(const void *s, size_t n) { return memchr_inv(s, 0, n) == NULL; }
static inline void memzero_explicit(void *s, size_t count) { memset(s, 0, count); barrier_data(s); }
#define memset_startat(obj, v, member) ({ u8 *__ptr = (u8 *)(obj); typeof(v) __val = (v); \
	memset(__ptr + offsetof(typeof(*(obj)), member), __val, sizeof(*(obj)) - offsetof(typeof(*(obj)), member)); })
#define memset_after(obj, v, member) ({ u8 *__ptr = (u8 *)(obj); typeof(v) __val = (v); \
	memset(__ptr + offsetofend(typeof(*(obj)), member), __val, sizeof(*(obj)) - offsetofend(typeof(*(obj)), member)); })
#define strtomem_pad(dest, src, pad) do { const size_t _dest_len = sizeof(dest); \
	const size_t _src_len = strnlen(src, _dest_len); memcpy(dest, src, _src_len); \
	memset((dest) + _src_len, pad, _dest_len - _src_len); } while (0)
#define strtomem(dest, src) memcpy(dest, src, strnlen(src, sizeof(dest)))
#define unsafe_memcpy(dst, src, bytes, justification) memcpy(dst, src, bytes)
#include <linux/args.h>
#endif
