/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_LINUX_SLAB_H
#define _LKPI_LINUX_SLAB_H
#include <linux/types.h>
#include <linux/gfp.h>
#include <linux/overflow.h>
#include <linux/cleanup.h>
#include <linux/compiler.h>

void *lkpi_kmalloc(size_t size, gfp_t flags) __malloc;
void *lkpi_krealloc(const void *p, size_t size, gfp_t flags);
void kfree(const void *p);
void kfree_sensitive(const void *p);
size_t ksize(const void *p);
#define ARCH_KMALLOC_MINALIGN 16
#define ARCH_DMA_MINALIGN 64
#define KMALLOC_MAX_SIZE (1UL << 30)
#define ZERO_SIZE_PTR ((void *)16)
#define ZERO_OR_NULL_PTR(x) ((unsigned long)(x) <= (unsigned long)ZERO_SIZE_PTR)

static inline void *kmalloc(size_t size, gfp_t flags) { return lkpi_kmalloc(size, flags); }
static inline void *kzalloc(size_t size, gfp_t flags) { return lkpi_kmalloc(size, flags | __GFP_ZERO); }
static inline void *kmalloc_array(size_t n, size_t size, gfp_t flags)
{ size_t bytes; if (unlikely(check_mul_overflow(n, size, &bytes))) return NULL; return kmalloc(bytes, flags); }
static inline void *kcalloc(size_t n, size_t size, gfp_t flags) { return kmalloc_array(n, size, flags | __GFP_ZERO); }
static inline void *krealloc(const void *p, size_t new_size, gfp_t flags) { return lkpi_krealloc(p, new_size, flags); }
static inline void *krealloc_array(void *p, size_t new_n, size_t new_size, gfp_t flags)
{ size_t bytes; if (unlikely(check_mul_overflow(new_n, new_size, &bytes))) return NULL; return krealloc(p, bytes, flags); }
#define kmalloc_node(size, flags, node) kmalloc(size, flags)
#define kzalloc_node(size, flags, node) kzalloc(size, flags)
#define kmalloc_track_caller(size, flags) kmalloc(size, flags)
#define kmalloc_node_track_caller(size, flags, node) kmalloc(size, flags)
#define kvmalloc(size, flags) kmalloc(size, flags)
#define kvzalloc(size, flags) kzalloc(size, flags)
#define kvmalloc_array(n, size, flags) kmalloc_array(n, size, flags)
#define kvcalloc(n, size, flags) kcalloc(n, size, flags)
#define kvrealloc(p, size, flags) krealloc(p, size, flags)
#define kvfree(p) kfree(p)
#define kvfree_sensitive(p, len) kfree(p)
#define kmalloc_obj(p, gfp) kmalloc(sizeof(*(p)), gfp)
#define kmalloc_size_roundup(size) (size)
static inline void *kmalloc_noprof(size_t size, gfp_t flags) { return kmalloc(size, flags); }
#define kzalloc_obj(T, gfp) ((T *)kzalloc(sizeof(T), gfp))

struct kmem_cache {
	const char *name;
	size_t size;
	void (*ctor)(void *);
};
#define SLAB_HWCACHE_ALIGN	((slab_flags_t)0x2000u)
#define SLAB_RECLAIM_ACCOUNT	((slab_flags_t)0x20000u)
#define SLAB_PANIC		((slab_flags_t)0x40000u)
#define SLAB_TYPESAFE_BY_RCU	((slab_flags_t)0x80000u)
#define SLAB_ACCOUNT		((slab_flags_t)0x4000000u)
#define SLAB_TEMPORARY		SLAB_RECLAIM_ACCOUNT
struct kmem_cache *kmem_cache_create_usercopy(const char *name, unsigned int size, unsigned int align,
    slab_flags_t flags, unsigned int useroffset, unsigned int usersize, void (*ctor)(void *));
#define kmem_cache_create(name, size, align, flags, ctor) \
	kmem_cache_create_usercopy(name, size, align, flags, 0, 0, ctor)
#define KMEM_CACHE(__struct, __flags) kmem_cache_create(#__struct, sizeof(struct __struct), \
	__alignof__(struct __struct), (__flags), NULL)
void kmem_cache_destroy(struct kmem_cache *s);
void *kmem_cache_alloc(struct kmem_cache *s, gfp_t flags);
static inline void *kmem_cache_zalloc(struct kmem_cache *k, gfp_t flags) { return kmem_cache_alloc(k, flags | __GFP_ZERO); }
void kmem_cache_free(struct kmem_cache *s, void *objp);
int kmem_cache_alloc_bulk(struct kmem_cache *s, gfp_t flags, size_t count, void **objects);
void kmem_cache_free_bulk(struct kmem_cache *s, size_t count, void **objects);
#define kmem_cache_alloc_noprof kmem_cache_alloc

DEFINE_FREE(kfree, void *, if (!IS_ERR_OR_NULL(_T)) kfree(_T))
DEFINE_FREE(kvfree, void *, if (!IS_ERR_OR_NULL(_T)) kvfree(_T))
#endif
