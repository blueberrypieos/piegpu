/*
 * SPDX-License-Identifier: BSD-2-Clause
 * Copyright (c) 2026 The Blueberry Pie OS Authors
 */

#include <linux/kernel.h>
#include <linux/string.h>
#include <linux/slab.h>
#include <linux/ctype.h>
#include <linux/uaccess.h>
#include <linux/err.h>

char *
strcpy(char *dst, const char *src)
{
	char *d = dst;
	while ((*d++ = *src++) != '\0')
		;
	return dst;
}

char *
strcat(char *dst, const char *src)
{
	strcpy(dst + strlen(dst), src);
	return dst;
}

char *
strnstr(const char *s1, const char *s2, size_t len)
{
	size_t l2 = strlen(s2);
	if (!l2)
		return (char *)s1;
	while (len >= l2) {
		len--;
		if (!memcmp(s1, s2, l2))
			return (char *)s1;
		s1++;
	}
	return NULL;
}

char *
strstr(const char *s1, const char *s2)
{
	return strnstr(s1, s2, strlen(s1));
}

char *
strchrnul(const char *s, int c)
{
	while (*s && *s != (char)c)
		s++;
	return (char *)s;
}

char *
strnchr(const char *s, size_t count, int c)
{
	while (count--) {
		if (*s == (char)c)
			return (char *)s;
		if (*s++ == '\0')
			break;
	}
	return NULL;
}

size_t
strspn(const char *s, const char *accept)
{
	size_t n = 0;
	while (s[n] && strchr(accept, s[n]))
		n++;
	return n;
}

size_t
strcspn(const char *s, const char *reject)
{
	size_t n = 0;
	while (s[n] && !strchr(reject, s[n]))
		n++;
	return n;
}

char *
strpbrk(const char *cs, const char *ct)
{
	for (; *cs; cs++)
		if (strchr(ct, *cs))
			return (char *)cs;
	return NULL;
}

ssize_t
sized_strscpy(char *dst, const char *src, size_t size)
{
	size_t len;
	if (size == 0)
		return -E2BIG;
	len = strnlen(src, size);
	if (len == size) {
		memcpy(dst, src, size - 1);
		dst[size - 1] = '\0';
		return -E2BIG;
	}
	memcpy(dst, src, len + 1);
	return len;
}

ssize_t
strscpy_pad(char *dst, const char *src, size_t size)
{
	ssize_t r = sized_strscpy(dst, src, size);
	size_t used = r < 0 ? size : (size_t)r + 1;
	if (used < size)
		memset(dst + used, 0, size - used);
	return r;
}

char *
skip_spaces(const char *str)
{
	while (isspace(*str))
		++str;
	return (char *)str;
}

char *
strim(char *s)
{
	size_t size = strlen(s);
	char *end;
	if (!size)
		return s;
	end = s + size - 1;
	while (end >= s && isspace(*end))
		end--;
	*(end + 1) = '\0';
	return skip_spaces(s);
}

char *
strreplace(char *s, char old, char new)
{
	for (; *s; ++s)
		if (*s == old)
			*s = new;
	return s;
}

void *
memchr_inv(const void *start, int c, size_t bytes)
{
	const u8 *p = start;
	for (size_t i = 0; i < bytes; i++)
		if (p[i] != (u8)c)
			return (void *)(p + i);
	return NULL;
}

void *
memscan(void *addr, int c, size_t size)
{
	u8 *p = addr;
	while (size) {
		if (*p == (u8)c)
			return p;
		p++;
		size--;
	}
	return p;
}

int
match_string(const char * const *array, size_t n, const char *string)
{
	for (size_t i = 0; i < n; i++) {
		if (!array[i])
			break;
		if (!strcmp(array[i], string))
			return i;
	}
	return -EINVAL;
}

bool
sysfs_streq(const char *s1, const char *s2)
{
	while (*s1 && *s1 == *s2) {
		s1++;
		s2++;
	}
	if (*s1 == *s2)
		return true;
	if (!*s1 && *s2 == '\n' && !s2[1])
		return true;
	if (*s1 == '\n' && !s1[1] && !*s2)
		return true;
	return false;
}

char *
kstrdup(const char *s, gfp_t gfp)
{
	if (!s)
		return NULL;
	size_t len = strlen(s) + 1;
	char *buf = kmalloc(len, gfp);
	if (buf)
		memcpy(buf, s, len);
	return buf;
}

const char *
kstrdup_const(const char *s, gfp_t gfp)
{
	return kstrdup(s, gfp);
}

void
kfree_const(const void *x)
{
	kfree(x);
}

char *
kstrndup(const char *s, size_t max, gfp_t gfp)
{
	if (!s)
		return NULL;
	size_t len = strnlen(s, max);
	char *buf = kmalloc(len + 1, gfp);
	if (buf) {
		memcpy(buf, s, len);
		buf[len] = '\0';
	}
	return buf;
}

void *
kmemdup(const void *src, size_t len, gfp_t gfp)
{
	void *p = kmalloc(len, gfp);
	if (p)
		memcpy(p, src, len);
	return p;
}

void *
kmemdup_array(const void *src, size_t count, size_t element_size, gfp_t gfp)
{
	return kmemdup(src, size_mul(element_size, count), gfp);
}

char *
kmemdup_nul(const char *s, size_t len, gfp_t gfp)
{
	char *buf = kmalloc(len + 1, gfp);
	if (buf) {
		memcpy(buf, s, len);
		buf[len] = '\0';
	}
	return buf;
}

void *
memdup_user(const void __user *src, size_t len)
{
	void *p = kmalloc(len, GFP_KERNEL);
	if (!p)
		return ERR_PTR(-ENOMEM);
	if (copy_from_user(p, src, len)) {
		kfree(p);
		return ERR_PTR(-EFAULT);
	}
	return p;
}

void *
vmemdup_user(const void __user *src, size_t len)
{
	return memdup_user(src, len);
}

void *
memdup_user_nul(const void __user *src, size_t len)
{
	char *p = kmalloc(len + 1, GFP_KERNEL);
	if (!p)
		return ERR_PTR(-ENOMEM);
	if (copy_from_user(p, src, len)) {
		kfree(p);
		return ERR_PTR(-EFAULT);
	}
	p[len] = '\0';
	return p;
}

void *
memdup_array_user(const void __user *src, size_t n, size_t size)
{
	size_t nbytes;
	if (check_mul_overflow(n, size, &nbytes))
		return ERR_PTR(-EOVERFLOW);
	return memdup_user(src, nbytes);
}

char *
strndup_user(const char __user *s, long n)
{
	long length = strnlen_user(s, n);
	if (!length)
		return ERR_PTR(-EFAULT);
	if (length > n)
		return ERR_PTR(-EINVAL);
	char *p = memdup_user(s, length);
	if (IS_ERR(p))
		return p;
	p[length - 1] = '\0';
	return p;
}

static unsigned long long
lkpi_strtoull(const char *cp, char **endp, unsigned int base)
{
	unsigned long long result = 0;
	if (!base) {
		base = 10;
		if (cp[0] == '0') {
			base = 8;
			if (tolower(cp[1]) == 'x' && isxdigit(cp[2])) {
				cp += 2;
				base = 16;
			}
		}
	} else if (base == 16 && cp[0] == '0' && tolower(cp[1]) == 'x') {
		cp += 2;
	}
	while (isxdigit(*cp)) {
		unsigned int value = isdigit(*cp) ? *cp - '0' : tolower(*cp) - 'a' + 10;
		if (value >= base)
			break;
		result = result * base + value;
		cp++;
	}
	if (endp)
		*endp = (char *)cp;
	return result;
}

unsigned long long
simple_strtoull(const char *cp, char **endp, unsigned int base)
{
	return lkpi_strtoull(cp, endp, base);
}

unsigned long
simple_strtoul(const char *cp, char **endp, unsigned int base)
{
	return lkpi_strtoull(cp, endp, base);
}

long
simple_strtol(const char *cp, char **endp, unsigned int base)
{
	if (*cp == '-')
		return -(long)lkpi_strtoull(cp + 1, endp, base);
	return lkpi_strtoull(cp, endp, base);
}

long long
simple_strtoll(const char *cp, char **endp, unsigned int base)
{
	if (*cp == '-')
		return -(long long)lkpi_strtoull(cp + 1, endp, base);
	return lkpi_strtoull(cp, endp, base);
}

int
kstrtoull(const char *s, unsigned int base, unsigned long long *res)
{
	char *end;
	if (*s == '+')
		s++;
	if (!*s)
		return -EINVAL;
	*res = lkpi_strtoull(s, &end, base);
	if (end == s)
		return -EINVAL;
	if (*end == '\n')
		end++;
	return *end ? -EINVAL : 0;
}

int
kstrtoll(const char *s, unsigned int base, long long *res)
{
	unsigned long long tmp;
	int rv;
	if (s[0] == '-') {
		rv = kstrtoull(s + 1, base, &tmp);
		if (rv < 0)
			return rv;
		*res = -tmp;
	} else {
		rv = kstrtoull(s, base, &tmp);
		if (rv < 0)
			return rv;
		*res = tmp;
	}
	return 0;
}

int
_kstrtoul(const char *s, unsigned int base, unsigned long *res)
{
	unsigned long long tmp;
	int rv = kstrtoull(s, base, &tmp);
	if (rv < 0)
		return rv;
	*res = tmp;
	return 0;
}

int
_kstrtol(const char *s, unsigned int base, long *res)
{
	long long tmp;
	int rv = kstrtoll(s, base, &tmp);
	if (rv < 0)
		return rv;
	*res = tmp;
	return 0;
}

int
kstrtouint(const char *s, unsigned int base, unsigned int *res)
{
	unsigned long long tmp;
	int rv = kstrtoull(s, base, &tmp);
	if (rv < 0)
		return rv;
	if (tmp != (unsigned int)tmp)
		return -ERANGE;
	*res = tmp;
	return 0;
}

int
kstrtoint(const char *s, unsigned int base, int *res)
{
	long long tmp;
	int rv = kstrtoll(s, base, &tmp);
	if (rv < 0)
		return rv;
	if (tmp != (int)tmp)
		return -ERANGE;
	*res = tmp;
	return 0;
}

int
kstrtobool(const char *s, bool *res)
{
	if (!s)
		return -EINVAL;
	switch (s[0]) {
	case 'y': case 'Y': case 't': case 'T': case '1':
		*res = true;
		return 0;
	case 'n': case 'N': case 'f': case 'F': case '0':
		*res = false;
		return 0;
	case 'o': case 'O':
		if (s[1] == 'n' || s[1] == 'N') { *res = true; return 0; }
		if (s[1] == 'f' || s[1] == 'F') { *res = false; return 0; }
		break;
	}
	return -EINVAL;
}

const char hex_asc[] = "0123456789abcdef";
const char hex_asc_upper[] = "0123456789ABCDEF";

int
hex_to_bin(unsigned char ch)
{
	if (ch >= '0' && ch <= '9')
		return ch - '0';
	ch = tolower(ch);
	if (ch >= 'a' && ch <= 'f')
		return ch - 'a' + 10;
	return -1;
}

int
hex2bin(u8 *dst, const char *src, size_t count)
{
	while (count--) {
		int hi = hex_to_bin(*src++), lo;
		if (hi < 0)
			return -EINVAL;
		lo = hex_to_bin(*src++);
		if (lo < 0)
			return -EINVAL;
		*dst++ = (hi << 4) | lo;
	}
	return 0;
}

char *
bin2hex(char *dst, const void *src, size_t count)
{
	const unsigned char *_src = src;
	while (count--)
		dst = hex_byte_pack(dst, *_src++);
	return dst;
}
