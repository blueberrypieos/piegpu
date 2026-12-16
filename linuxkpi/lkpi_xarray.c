/*
 * SPDX-License-Identifier: BSD-2-Clause
 * Copyright (c) 2026 The Blueberry Pie OS Authors
 */

#include <linux/kernel.h>
#include <linux/xarray.h>
#include <linux/idr.h>
#include <linux/slab.h>
#include <linux/string.h>
#include <lkpi/sleeplock.h>

#define A_LOCK(xa) lkpi_sleeplock_lock(&(xa)->lkpi_lock)
#define A_UNLOCK(xa) lkpi_sleeplock_unlock(&(xa)->lkpi_lock)

#define XA_BITS 6
#define XA_SIZE (1U << XA_BITS)
#define XA_MASK (XA_SIZE - 1)

struct lkpi_xa_node {
	unsigned long used, full, present;
	void *slots[XA_SIZE];
};

static void *
xa_get(const struct xarray *xa, unsigned long index)
{
	struct lkpi_xa_node *node = xa->root;
	unsigned int shift = xa->shift;
	if ((index >> shift) > XA_MASK)
		return NULL;
	while (node && shift) {
		node = node->slots[(index >> shift) & XA_MASK];
		shift -= XA_BITS;
	}
	return node ? node->slots[index & XA_MASK] : NULL;
}

static void
xa_link(struct lkpi_xa_node *node, unsigned int slot, void *entry, unsigned int shift)
{
	struct lkpi_xa_node *child = entry;
	unsigned long bit = 1UL << slot;
	node->slots[slot] = entry;
	node->used = (node->used & ~bit) | (entry ? bit : 0);
	bool present = entry && (shift ? child->present != 0 : !xa_is_zero(entry));
	bool full = entry && (!shift || child->full == ~0UL);
	node->present = (node->present & ~bit) | (present ? bit : 0);
	node->full = (node->full & ~bit) | (full ? bit : 0);
}

static int
xa_update(struct lkpi_xa_node **link, unsigned int shift, unsigned long index, void *entry, gfp_t gfp)
{
	struct lkpi_xa_node *node = *link;
	if (!node) {
		node = kzalloc(sizeof(*node), gfp);
		if (!node)
			return -ENOMEM;
	}
	unsigned int slot = (index >> shift) & XA_MASK;
	if (shift) {
		struct lkpi_xa_node *child = node->slots[slot];
		int error = xa_update(&child, shift - XA_BITS, index, entry, gfp);
		if (error) {
			if (!*link)
				kfree(node);
			return error;
		}
		entry = child;
	}
	xa_link(node, slot, entry, shift);
	if (!node->used) {
		kfree(node);
		node = NULL;
	}
	*link = node;
	return 0;
}

static int
xa_put(struct xarray *xa, unsigned long index, void *old, void *entry, gfp_t gfp)
{
	if (old == entry)
		return 0;
	struct lkpi_xa_node *root = xa->root;
	unsigned int shift = xa->shift;
	while ((index >> shift) > XA_MASK) {
		shift += XA_BITS;
		if (root) {
			struct lkpi_xa_node *parent = kzalloc(sizeof(*parent), gfp);
			if (!parent)
				goto fail;
			xa_link(parent, 0, root, shift);
			root = parent;
		}
	}
	if (xa_update(&root, shift, index, entry, gfp))
		goto fail;
	xa->root = root;
	xa->shift = root ? shift : 0;
	if (!old)
		xa->count++;
	else if (!entry)
		xa->count--;
	return 0;
fail:
	while (root != xa->root) {
		struct lkpi_xa_node *parent = root;
		root = root->slots[0];
		kfree(parent);
	}
	return -ENOMEM;
}

static bool
xa_search(struct lkpi_xa_node *node, unsigned int shift, unsigned long base,
    unsigned long start, unsigned long max, bool vacant, unsigned long *index)
{
	if (!node) {
		if (vacant)
			*index = start;
		return vacant;
	}
	unsigned int first = (start - base) >> shift;
	unsigned long mask = (vacant ? ~node->full : node->present) & (~0UL << first);
	while (mask) {
		unsigned int slot = __builtin_ctzl(mask);
		if (slot > ((max - base) >> shift))
			break;
		unsigned long key = base + ((unsigned long)slot << shift);
		if (!shift) {
			*index = key;
			return true;
		}
		if (xa_search(node->slots[slot], shift - XA_BITS, key,
		    slot == first ? start : key, max, vacant, index))
			return true;
		mask &= mask - 1;
	}
	return false;
}

static void
xa_free_nodes(struct lkpi_xa_node *node, unsigned int shift)
{
	if (node && shift)
		for (unsigned long bits = node->used; bits; bits &= bits - 1)
			xa_free_nodes(node->slots[__builtin_ctzl(bits)], shift - XA_BITS);
	kfree(node);
}

static inline void *
xa_out(void *entry)
{
	return xa_is_zero(entry) ? NULL : entry;
}

void *
xa_load(struct xarray *xa, unsigned long index)
{
	A_LOCK(xa);
	void *entry = xa_get(xa, index);
	A_UNLOCK(xa);
	return xa_out(entry);
}

static void *
__xa_store_nolock(struct xarray *xa, unsigned long index, void *entry, gfp_t gfp)
{
	void *old = xa_get(xa, index);
	int e = xa_put(xa, index, old, entry, gfp);
	return e ? XA_ERROR(e) : xa_out(old);
}

void *
__xa_store(struct xarray *xa, unsigned long index, void *entry, gfp_t gfp)
{
	A_LOCK(xa);
	void * r = __xa_store_nolock(xa, index, entry, gfp);
	A_UNLOCK(xa);
	return r;
}

void *
xa_store(struct xarray *xa, unsigned long index, void *entry, gfp_t gfp)
{
	xa_lock(xa);
	void *r = __xa_store(xa, index, entry, gfp);
	xa_unlock(xa);
	return r;
}

void *
__xa_erase(struct xarray *xa, unsigned long index)
{
	A_LOCK(xa);
	void *r = __xa_store_nolock(xa, index, NULL, 0);
	A_UNLOCK(xa);
	return r;
}

void *
xa_erase(struct xarray *xa, unsigned long index)
{
	xa_lock(xa);
	void *r = __xa_erase(xa, index);
	xa_unlock(xa);
	return r;
}

static void *
__xa_cmpxchg_nolock(struct xarray *xa, unsigned long index, void *old, void *entry, gfp_t gfp)
{
	void *cur = xa_get(xa, index);
	if (cur != old)
		return xa_out(cur);
	int e = xa_put(xa, index, cur, entry, gfp);
	return e ? XA_ERROR(e) : xa_out(cur);
}

void *
__xa_cmpxchg(struct xarray *xa, unsigned long index, void *old, void *entry, gfp_t gfp)
{
	A_LOCK(xa);
	void * r = __xa_cmpxchg_nolock(xa, index, old, entry, gfp);
	A_UNLOCK(xa);
	return r;
}

void *
xa_cmpxchg(struct xarray *xa, unsigned long index, void *old, void *entry, gfp_t gfp)
{
	xa_lock(xa);
	void *r = __xa_cmpxchg(xa, index, old, entry, gfp);
	xa_unlock(xa);
	return r;
}

static int
__xa_insert_nolock(struct xarray *xa, unsigned long index, void *entry, gfp_t gfp)
{
	if (xa_get(xa, index))
		return -EBUSY;
	return xa_put(xa, index, NULL, entry ? entry : XA_ZERO_ENTRY, gfp);
}

int
__xa_insert(struct xarray *xa, unsigned long index, void *entry, gfp_t gfp)
{
	A_LOCK(xa);
	int r = __xa_insert_nolock(xa, index, entry, gfp);
	A_UNLOCK(xa);
	return r;
}

int
xa_insert(struct xarray *xa, unsigned long index, void *entry, gfp_t gfp)
{
	xa_lock(xa);
	int r = __xa_insert(xa, index, entry, gfp);
	xa_unlock(xa);
	return r;
}

static int
__xa_alloc_nolock(struct xarray *xa, u32 *id, void *entry, struct xa_limit limit, gfp_t gfp)
{
	unsigned long want = limit.min;
	if ((xa->xa_flags & XA_FLAGS_ZERO_BUSY) && want == 0)
		want = 1;
	if (want > limit.max)
		return -EBUSY;
	if ((want >> xa->shift) <= XA_MASK &&
	    !xa_search(xa->root, xa->shift, 0, want, limit.max, true, &want)) {
		if (xa->shift + XA_BITS >= 32)
			return -EBUSY;
		want = 1UL << (xa->shift + XA_BITS);
		if (want > limit.max)
			return -EBUSY;
	}
	int e = xa_put(xa, want, NULL, entry ? entry : XA_ZERO_ENTRY, gfp);
	if (!e)
		*id = want;
	return e;
}

int
__xa_alloc(struct xarray *xa, u32 *id, void *entry, struct xa_limit limit, gfp_t gfp)
{
	A_LOCK(xa);
	int r = __xa_alloc_nolock(xa, id, entry, limit, gfp);
	A_UNLOCK(xa);
	return r;
}

int
xa_alloc(struct xarray *xa, u32 *id, void *entry, struct xa_limit limit, gfp_t gfp)
{
	xa_lock(xa);
	int r = __xa_alloc(xa, id, entry, limit, gfp);
	xa_unlock(xa);
	return r;
}

int
__xa_alloc_cyclic(struct xarray *xa, u32 *id, void *entry, struct xa_limit limit, u32 *next, gfp_t gfp)
{
	u32 min = limit.min;
	int ret;
	limit.min = max(min, *next);
	ret = __xa_alloc(xa, id, entry, limit, gfp);
	if (ret == -EBUSY && limit.min > min) {
		limit.min = min;
		ret = __xa_alloc(xa, id, entry, limit, gfp);
		if (ret == 0)
			ret = 1;
	}
	if (ret >= 0) {
		*next = *id + 1;
		if (*next == 0)
			xa->xa_flags |= XA_FLAGS_ALLOC_WRAPPED;
	}
	return ret;
}

int
xa_alloc_cyclic(struct xarray *xa, u32 *id, void *entry, struct xa_limit limit, u32 *next, gfp_t gfp)
{
	xa_lock(xa);
	int r = __xa_alloc_cyclic(xa, id, entry, limit, next, gfp);
	xa_unlock(xa);
	return r;
}

void *
xa_find(struct xarray *xa, unsigned long *indexp, unsigned long max, xa_mark_t filter)
{
	void *entry = NULL;
	A_LOCK(xa);
	if (*indexp <= max && (*indexp >> xa->shift) <= XA_MASK &&
	    xa_search(xa->root, xa->shift, 0, *indexp, max, false, indexp))
		entry = xa_get(xa, *indexp);
	A_UNLOCK(xa);
	return entry;
}

void *
xa_find_after(struct xarray *xa, unsigned long *indexp, unsigned long max, xa_mark_t filter)
{
	unsigned long index = *indexp + 1;
	if (index == 0)
		return NULL;
	void *entry = xa_find(xa, &index, max, filter);
	if (entry)
		*indexp = index;
	return entry;
}

void
xa_destroy(struct xarray *xa)
{
	A_LOCK(xa);
	xa_free_nodes(xa->root, xa->shift);
	xa->root = NULL;
	xa->count = xa->shift = 0;
	A_UNLOCK(xa);
}

int
idr_alloc_u32(struct idr *idr, void *ptr, u32 *nextid, unsigned long max, gfp_t gfp)
{
	u32 base = idr->idr_base;
	u32 id;
	int e = xa_alloc(&idr->idr_rt, &id, ptr, XA_LIMIT(*nextid - base, max - base), gfp);
	if (e)
		return e == -EBUSY ? -ENOSPC : e;
	*nextid = id + base;
	return 0;
}

int
idr_alloc(struct idr *idr, void *ptr, int start, int end, gfp_t gfp)
{
	u32 id = start;
	int ret;
	if (WARN_ON_ONCE(start < 0))
		return -EINVAL;
	ret = idr_alloc_u32(idr, ptr, &id, end > 0 ? end - 1 : INT_MAX, gfp);
	if (ret)
		return ret;
	return id;
}

int
idr_alloc_cyclic(struct idr *idr, void *ptr, int start, int end, gfp_t gfp)
{
	u32 id = idr->idr_next;
	int err, max = end > 0 ? end - 1 : INT_MAX;
	if ((int)id < start)
		id = start;
	err = idr_alloc_u32(idr, ptr, &id, max, gfp);
	if (err == -ENOSPC && id > (u32)start) {
		id = start;
		err = idr_alloc_u32(idr, ptr, &id, max, gfp);
	}
	if (err)
		return err;
	idr->idr_next = id + 1;
	return id;
}

void *
idr_remove(struct idr *idr, unsigned long id)
{
	return xa_erase(&idr->idr_rt, id - idr->idr_base);
}

void *
idr_find(const struct idr *idr, unsigned long id)
{
	return xa_load((struct xarray *)&idr->idr_rt, id - idr->idr_base);
}

void *
idr_replace(struct idr *idr, void *ptr, unsigned long id)
{
	struct xarray *xa = &idr->idr_rt;
	void *old = ERR_PTR(-ENOENT);
	A_LOCK(xa);
	unsigned long index = id - idr->idr_base;
	void *entry = xa_get(xa, index);
	if (entry) {
		old = xa_out(entry);
		xa_put(xa, index, entry, ptr ? ptr : XA_ZERO_ENTRY, 0);
	}
	A_UNLOCK(xa);
	return old;
}

int
idr_for_each(const struct idr *idr, int (*fn)(int id, void *p, void *data), void *data)
{
	unsigned long index = 0;
	void *entry;
	xa_for_each((struct xarray *)&idr->idr_rt, index, entry) {
		int ret = fn(index + idr->idr_base, entry, data);
		if (ret)
			return ret;
	}
	return 0;
}

void *
idr_get_next_ul(struct idr *idr, unsigned long *nextid)
{
	unsigned long index = *nextid;
	if (index < idr->idr_base)
		index = idr->idr_base;
	index -= idr->idr_base;
	void *entry = xa_find(&idr->idr_rt, &index, ULONG_MAX, XA_PRESENT);
	if (entry)
		*nextid = index + idr->idr_base;
	return entry;
}

void *
idr_get_next(struct idr *idr, int *nextid)
{
	unsigned long id = *nextid;
	void *entry = idr_get_next_ul(idr, &id);
	if (entry == NULL || id > INT_MAX)
		return NULL;
	*nextid = id;
	return entry;
}

void
idr_destroy(struct idr *idr)
{
	xa_destroy(&idr->idr_rt);
}

int
ida_alloc_range(struct ida *ida, unsigned int min, unsigned int max, gfp_t gfp)
{
	u32 id;
	if ((int)min < 0)
		return -ENOSPC;
	if ((int)max < 0)
		max = INT_MAX;
	int e = xa_alloc(&ida->xa, &id, XA_ZERO_ENTRY, XA_LIMIT(min, max), gfp);
	if (e)
		return e == -EBUSY ? -ENOSPC : e;
	return id;
}

void
ida_free(struct ida *ida, unsigned int id)
{
	xa_lock(&ida->xa);
	__xa_erase(&ida->xa, id);
	xa_unlock(&ida->xa);
}

void
ida_destroy(struct ida *ida)
{
	xa_destroy(&ida->xa);
}
