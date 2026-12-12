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

static unsigned int
xa_pos(const struct xarray *xa, unsigned long index)
{
	unsigned int lo = 0, hi = xa->count;
	while (lo < hi) {
		unsigned int mid = (lo + hi) / 2;
		if (xa->slots[mid].index < index)
			lo = mid + 1;
		else
			hi = mid;
	}
	return lo;
}

static int
xa_grow(struct xarray *xa, gfp_t gfp)
{
	if (xa->count < xa->cap)
		return 0;
	unsigned int cap = xa->cap ? xa->cap * 2 : 8;
	struct lkpi_xa_slot *n = krealloc(xa->slots, cap * sizeof(*n), gfp & ~__GFP_ZERO);
	if (n == NULL)
		return -ENOMEM;
	xa->slots = n;
	xa->cap = cap;
	return 0;
}

static int
xa_put(struct xarray *xa, unsigned int pos, unsigned long index, void *entry, gfp_t gfp)
{
	int e = xa_grow(xa, gfp);
	if (e)
		return e;
	memmove(&xa->slots[pos + 1], &xa->slots[pos], (xa->count - pos) * sizeof(xa->slots[0]));
	xa->slots[pos].index = index;
	xa->slots[pos].entry = entry;
	xa->count++;
	return 0;
}

static void
xa_remove_at(struct xarray *xa, unsigned int pos)
{
	memmove(&xa->slots[pos], &xa->slots[pos + 1], (xa->count - pos - 1) * sizeof(xa->slots[0]));
	xa->count--;
}

static inline void *
xa_out(void *entry)
{
	return xa_is_zero(entry) ? NULL : entry;
}

void *
xa_load(struct xarray *xa, unsigned long index)
{
	void *entry = NULL;
	A_LOCK(xa);
	unsigned int pos = xa_pos(xa, index);
	if (pos < xa->count && xa->slots[pos].index == index)
		entry = xa->slots[pos].entry;
	A_UNLOCK(xa);
	return xa_out(entry);
}

static void *
__xa_store_nolock(struct xarray *xa, unsigned long index, void *entry, gfp_t gfp)
{
	unsigned int pos = xa_pos(xa, index);
	bool found = pos < xa->count && xa->slots[pos].index == index;
	void *old = found ? xa->slots[pos].entry : NULL;
	if (entry == NULL && (xa->xa_flags & XA_FLAGS_TRACK_FREE) == 0) {
		if (found)
			xa_remove_at(xa, pos);
		return xa_out(old);
	}
	if (entry == NULL) {
		if (found)
			xa_remove_at(xa, pos);
		return xa_out(old);
	}
	if (found) {
		xa->slots[pos].entry = entry;
		return xa_out(old);
	}
	int e = xa_put(xa, pos, index, entry, gfp);
	return e ? XA_ERROR(e) : NULL;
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

static void *
__xa_erase_nolock(struct xarray *xa, unsigned long index)
{
	unsigned int pos = xa_pos(xa, index);
	if (pos < xa->count && xa->slots[pos].index == index) {
		void *old = xa->slots[pos].entry;
		xa_remove_at(xa, pos);
		return xa_out(old);
	}
	return NULL;
}

void *
__xa_erase(struct xarray *xa, unsigned long index)
{
	A_LOCK(xa);
	void * r = __xa_erase_nolock(xa, index);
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
	unsigned int pos = xa_pos(xa, index);
	bool found = pos < xa->count && xa->slots[pos].index == index;
	void *cur = found ? xa->slots[pos].entry : NULL;
	if (cur != old)
		return xa_out(cur);
	if (entry == NULL) {
		if (found)
			xa_remove_at(xa, pos);
	} else if (found) {
		xa->slots[pos].entry = entry;
	} else {
		int e = xa_put(xa, pos, index, entry, gfp);
		if (e)
			return XA_ERROR(e);
	}
	return xa_out(cur);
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
	unsigned int pos = xa_pos(xa, index);
	if (pos < xa->count && xa->slots[pos].index == index)
		return -EBUSY;
	return xa_put(xa, pos, index, entry ? entry : XA_ZERO_ENTRY, gfp);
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
xa_find_free(struct xarray *xa, u32 min, u32 max, u32 *id, unsigned int *posp)
{
	if (xa->xa_flags & XA_FLAGS_ZERO_BUSY && min == 0)
		min = 1;
	unsigned long want = min;
	unsigned int pos = xa_pos(xa, min);
	while (pos < xa->count && xa->slots[pos].index == want) {
		want++;
		pos++;
	}
	if (want > max)
		return -EBUSY;
	*id = want;
	*posp = pos;
	return 0;
}

static int
__xa_alloc_nolock(struct xarray *xa, u32 *id, void *entry, struct xa_limit limit, gfp_t gfp)
{
	unsigned int pos;
	u32 got;
	int e = xa_find_free(xa, limit.min, limit.max, &got, &pos);
	if (e)
		return e;
	e = xa_put(xa, pos, got, entry ? entry : XA_ZERO_ENTRY, gfp);
	if (e)
		return e;
	*id = got;
	return 0;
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
	for (unsigned int pos = xa_pos(xa, *indexp); pos < xa->count && xa->slots[pos].index <= max; pos++) {
		if (xa_is_zero(xa->slots[pos].entry))
			continue;
		*indexp = xa->slots[pos].index;
		entry = xa->slots[pos].entry;
		break;
	}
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
	kfree(xa->slots);
	xa->slots = NULL;
	xa->count = xa->cap = 0;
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
	unsigned int pos = xa_pos(xa, id - idr->idr_base);
	if (pos < xa->count && xa->slots[pos].index == id - idr->idr_base) {
		old = xa_out(xa->slots[pos].entry);
		xa->slots[pos].entry = ptr ? ptr : XA_ZERO_ENTRY;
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
