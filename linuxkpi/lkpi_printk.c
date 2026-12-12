/*
 * SPDX-License-Identifier: BSD-2-Clause
 * Copyright (c) 2026 The Blueberry Pie OS Authors
 */

#include <linux/kernel.h>
#include <linux/string.h>
#include <linux/slab.h>
#include <linux/ctype.h>
#include <linux/printk.h>
#include <linux/seq_file.h>
#include <linux/seq_buf.h>
#include <linux/device.h>
#include <linux/ioport.h>
#include <linux/of.h>
#include <linux/dcache.h>
#include <asm/page.h>
#include <lkpi/darwin.h>

struct lkpi_out {
	char *buf;
	size_t size, len;
};

static void
out_c(struct lkpi_out *o, char c)
{
	if (o->len + 1 < o->size)
		o->buf[o->len] = c;
	o->len++;
}

static void
out_s(struct lkpi_out *o, const char *s, int width, int prec, bool left)
{
	int n = 0;
	if (s == NULL)
		s = "(null)";
	while ((prec < 0 || n < prec) && s[n])
		n++;
	if (!left)
		for (int i = n; i < width; i++)
			out_c(o, ' ');
	for (int i = 0; i < n; i++)
		out_c(o, s[i]);
	if (left)
		for (int i = n; i < width; i++)
			out_c(o, ' ');
}

#define F_LEFT	1
#define F_PLUS	2
#define F_SPACE	4
#define F_ALT	8
#define F_ZERO	16
#define F_UPPER	32
#define F_SIGNED 64

static void
out_num(struct lkpi_out *o, unsigned long long v, int base, int flags, int width, int prec)
{
	char tmp[66];
	const char *digits = (flags & F_UPPER) ? "0123456789ABCDEF" : "0123456789abcdef";
	char sign = 0;
	int n = 0;

	if ((flags & F_SIGNED) && (long long)v < 0) {
		sign = '-';
		v = -(long long)v;
	} else if ((flags & F_SIGNED) && (flags & F_PLUS)) {
		sign = '+';
	} else if ((flags & F_SIGNED) && (flags & F_SPACE)) {
		sign = ' ';
	}
	if (v == 0 && prec != 0)
		tmp[n++] = '0';
	while (v) {
		tmp[n++] = digits[v % base];
		v /= base;
	}
	int digits_n = n < prec ? prec : n;
	int prefix = 0;
	if ((flags & F_ALT) && base == 16)
		prefix = 2;
	else if ((flags & F_ALT) && base == 8 && tmp[n - 1] != '0')
		prefix = 1;
	int total = digits_n + prefix + (sign ? 1 : 0);
	if (!(flags & F_LEFT) && !(flags & F_ZERO && prec < 0))
		for (int i = total; i < width; i++)
			out_c(o, ' ');
	if (sign)
		out_c(o, sign);
	if (prefix) {
		out_c(o, '0');
		if (base == 16)
			out_c(o, (flags & F_UPPER) ? 'X' : 'x');
	}
	if (!(flags & F_LEFT) && (flags & F_ZERO) && prec < 0)
		for (int i = total; i < width; i++)
			out_c(o, '0');
	for (int i = n; i < digits_n; i++)
		out_c(o, '0');
	while (n)
		out_c(o, tmp[--n]);
	if (flags & F_LEFT)
		for (int i = total; i < width; i++)
			out_c(o, ' ');
}

static void lkpi_format(struct lkpi_out *o, const char *fmt, va_list ap);

static const char *
pointer_ext(struct lkpi_out *o, const char *fmt, void *p, int flags, int width, int prec)
{
	char c = *fmt;
	switch (c) {
	case 'V': {
		struct va_format *vaf = p;
		va_list va;
		va_copy(va, *vaf->va);
		lkpi_format(o, vaf->fmt, va);
		va_end(va);
		return fmt + 1;
	}
	case '4':
		if (fmt[1] == 'c' && fmt[2] == 'c') {
			u32 v = *(u32 *)p;
			for (int i = 0; i < 4; i++) {
				unsigned char ch = (v >> (8 * i)) & 0x7f;
				out_c(o, isascii(ch) && isprint(ch) ? ch : '.');
			}
			out_c(o, ' ');
			out_s(o, (v & (1U << 31)) ? "big-endian" : "little-endian", -1, -1, false);
			out_s(o, " (0x", -1, -1, false);
			out_num(o, v, 16, F_ZERO, 8, -1);
			out_c(o, ')');
			return fmt + 3;
		}
		break;
	case 'e': {
		long err = (long)p;
		out_num(o, err, 10, F_SIGNED, 0, -1);
		return fmt + 1;
	}
	case 'r':
	case 'R': {
		struct resource *r = p;
		out_c(o, '[');
		out_s(o, "mem ", -1, -1, false);
		out_num(o, r->start, 16, F_ALT | F_ZERO, 10, -1);
		out_c(o, '-');
		out_num(o, r->end, 16, F_ALT | F_ZERO, 10, -1);
		out_c(o, ']');
		return fmt + 1;
	}
	case 'h': {
		const u8 *b = p;
		char sep = ' ';
		fmt++;
		if (*fmt == 'C') { sep = ':'; fmt++; }
		else if (*fmt == 'D') { sep = '-'; fmt++; }
		else if (*fmt == 'N') { sep = 0; fmt++; }
		int n = width > 0 ? width : 1;
		for (int i = 0; i < n && i < 64; i++) {
			if (i && sep)
				out_c(o, sep);
			out_num(o, b[i], 16, F_ZERO, 2, -1);
		}
		return fmt;
	}
	case 'a': {
		if (fmt[1] == 'd') {
			out_num(o, *(dma_addr_t *)p, 16, F_ALT | F_ZERO, 18, -1);
			return fmt + 2;
		}
		out_num(o, *(phys_addr_t *)p, 16, F_ALT | F_ZERO, 18, -1);
		return fmt + (fmt[1] == 'p' ? 2 : 1);
	}
	case 'O':
		if (fmt[1] == 'F') {
			struct device_node *np = p;
			fmt += 2;
			while (*fmt == 'f' || *fmt == 'n' || *fmt == 'p' || *fmt == 'P' || *fmt == 'c' || *fmt == 'C' || *fmt == 'F')
				fmt++;
			out_s(o, np ? np->full_name : "(null)", -1, -1, false);
			return fmt;
		}
		break;
	case 'D':
	case 'd': {
		out_s(o, "(file)", -1, -1, false);
		return fmt + 1;
	}
	case 'b': {
		const unsigned long *bm = p;
		int n = width;
		bool list = fmt[1] == 'l';
		if (list) {
			bool first = true;
			for (int i = 0; i < n; i++)
				if (test_bit(i, bm)) {
					if (!first)
						out_c(o, ',');
					out_num(o, i, 10, 0, 0, -1);
					first = false;
				}
			return fmt + 2;
		}
		for (int i = (n + 31) / 32 - 1; i >= 0; i--) {
			u32 w = (bm[i / 2] >> (32 * (i % 2))) & 0xffffffff;
			out_num(o, w, 16, F_ZERO, 8, -1);
			if (i)
				out_c(o, ',');
		}
		return fmt + 1;
	}
	case 's':
	case 'S':
	case 'B':
	case 'F':
	case 'f':
		out_num(o, (unsigned long)p, 16, F_ALT, 0, -1);
		return fmt + 1 + (fmt[1] == 'b' || fmt[1] == 'R' ? 1 : 0);
	case 'K':
	case 'x':
	case 'X':
		out_num(o, (unsigned long)p, 16, F_ALT, 0, -1);
		return fmt + 1;
	case 't':
		out_s(o, "(time)", -1, -1, false);
		fmt++;
		while (isalpha(*fmt))
			fmt++;
		return fmt;
	default:
		break;
	}
	if (p == NULL)
		out_s(o, "(null)", width, -1, flags & F_LEFT);
	else
		out_num(o, (unsigned long)p, 16, F_ALT | (flags & F_LEFT), width, -1);
	return fmt;
}

static void
lkpi_format(struct lkpi_out *o, const char *fmt, va_list ap)
{
	while (*fmt) {
		if (*fmt != '%') {
			out_c(o, *fmt++);
			continue;
		}
		fmt++;
		if (*fmt == '%') {
			out_c(o, *fmt++);
			continue;
		}
		int flags = 0, width = -1, prec = -1;
		for (;; fmt++) {
			if (*fmt == '-') flags |= F_LEFT;
			else if (*fmt == '+') flags |= F_PLUS;
			else if (*fmt == ' ') flags |= F_SPACE;
			else if (*fmt == '#') flags |= F_ALT;
			else if (*fmt == '0') flags |= F_ZERO;
			else break;
		}
		if (*fmt == '*') {
			width = va_arg(ap, int);
			if (width < 0) {
				flags |= F_LEFT;
				width = -width;
			}
			fmt++;
		} else if (isdigit(*fmt)) {
			width = 0;
			while (isdigit(*fmt))
				width = width * 10 + (*fmt++ - '0');
		}
		if (*fmt == '.') {
			fmt++;
			prec = 0;
			if (*fmt == '*') {
				prec = va_arg(ap, int);
				fmt++;
			} else {
				while (isdigit(*fmt))
					prec = prec * 10 + (*fmt++ - '0');
			}
		}
		int len = 0;
		for (;;) {
			if (*fmt == 'l') { len = len == 1 ? 2 : 1; fmt++; }
			else if (*fmt == 'h') { len = len == -1 ? -2 : -1; fmt++; }
			else if (*fmt == 'z' || *fmt == 'Z' || *fmt == 't') { len = 3; fmt++; }
			else if (*fmt == 'L' || *fmt == 'q' || *fmt == 'j') { len = 2; fmt++; }
			else break;
		}
		char c = *fmt++;
		unsigned long long v;
		switch (c) {
		case 'c':
			if (!(flags & F_LEFT))
				for (int i = 1; i < width; i++)
					out_c(o, ' ');
			out_c(o, (char)va_arg(ap, int));
			if (flags & F_LEFT)
				for (int i = 1; i < width; i++)
					out_c(o, ' ');
			break;
		case 's':
			out_s(o, va_arg(ap, const char *), width, prec, flags & F_LEFT);
			break;
		case 'p':
			fmt = pointer_ext(o, fmt, va_arg(ap, void *), flags, width, prec);
			break;
		case 'd':
		case 'i':
			if (len == 2) v = va_arg(ap, long long);
			else if (len == 1 || len == 3) v = va_arg(ap, long);
			else if (len == -1) v = (short)va_arg(ap, int);
			else if (len == -2) v = (signed char)va_arg(ap, int);
			else v = va_arg(ap, int);
			out_num(o, v, 10, flags | F_SIGNED, width, prec);
			break;
		case 'u':
		case 'x':
		case 'X':
		case 'o':
			if (len == 2) v = va_arg(ap, unsigned long long);
			else if (len == 1 || len == 3) v = va_arg(ap, unsigned long);
			else if (len == -1) v = (unsigned short)va_arg(ap, unsigned int);
			else if (len == -2) v = (unsigned char)va_arg(ap, unsigned int);
			else v = va_arg(ap, unsigned int);
			out_num(o, v, c == 'u' ? 10 : c == 'o' ? 8 : 16, flags | (c == 'X' ? F_UPPER : 0), width, prec);
			break;
		case 'n':
			(void)va_arg(ap, void *);
			break;
		case '\0':
			return;
		default:
			out_c(o, '%');
			out_c(o, c);
			break;
		}
	}
}

int
lkpi_vsnprintf(char *buf, size_t size, const char *fmt, va_list args)
{
	struct lkpi_out o = { buf, size, 0 };
	lkpi_format(&o, fmt, args);
	if (size > 0)
		buf[o.len < size ? o.len : size - 1] = '\0';
	return (int)o.len;
}

int
lkpi_snprintf(char *buf, size_t size, const char *fmt, ...)
{
	va_list ap;
	va_start(ap, fmt);
	int n = lkpi_vsnprintf(buf, size, fmt, ap);
	va_end(ap);
	return n;
}

int
lkpi_vscnprintf(char *buf, size_t size, const char *fmt, va_list args)
{
	int n = lkpi_vsnprintf(buf, size, fmt, args);
	if (size == 0)
		return 0;
	return n < (int)size ? n : (int)size - 1;
}

int
lkpi_scnprintf(char *buf, size_t size, const char *fmt, ...)
{
	va_list ap;
	va_start(ap, fmt);
	int n = lkpi_vscnprintf(buf, size, fmt, ap);
	va_end(ap);
	return n;
}

int
lkpi_vsprintf(char *buf, const char *fmt, va_list args)
{
	return lkpi_vsnprintf(buf, INT_MAX, fmt, args);
}

int
lkpi_sprintf(char *buf, const char *fmt, ...)
{
	va_list ap;
	va_start(ap, fmt);
	int n = lkpi_vsnprintf(buf, INT_MAX, fmt, ap);
	va_end(ap);
	return n;
}

char *
kvasprintf(gfp_t gfp, const char *fmt, va_list ap)
{
	va_list aq;
	va_copy(aq, ap);
	int n = lkpi_vsnprintf(NULL, 0, fmt, aq);
	va_end(aq);
	char *p = kmalloc(n + 1, gfp);
	if (p)
		lkpi_vsnprintf(p, n + 1, fmt, ap);
	return p;
}

const char *
kvasprintf_const(gfp_t gfp, const char *fmt, va_list ap)
{
	return kvasprintf(gfp, fmt, ap);
}

char *
kasprintf(gfp_t gfp, const char *fmt, ...)
{
	va_list ap;
	va_start(ap, fmt);
	char *p = kvasprintf(gfp, fmt, ap);
	va_end(ap);
	return p;
}

int
vprintk(const char *fmt, va_list args)
{
	char buf[2048];
	int n = lkpi_vsnprintf(buf, sizeof(buf), fmt, args);
	const char *s = buf;
	bool cont = false;
	int level = 4;
	while (s[0] == KERN_SOH_ASCII && s[1]) {
		if (s[1] == 'c')
			cont = true;
		else if (s[1] >= '0' && s[1] <= '7')
			level = s[1] - '0';
		s += 2;
	}
	if (level == 7)
		return n;
	size_t length = strlen(s);
	bool ended = length && s[length - 1] == '\n';
	char line[2096];
	lkpi_snprintf(line, sizeof(line), "%s%s%s", cont ? "" : "pie-gpud: ", s, cont || ended ? "" : "\n");
	lkpi_darwin_log(line);
	return n;
}

int
_printk(const char *fmt, ...)
{
	va_list ap;
	va_start(ap, fmt);
	int n = vprintk(fmt, ap);
	va_end(ap);
	return n;
}

void
print_hex_dump(const char *level, const char *prefix_str, int prefix_type, int rowsize,
    int groupsize, const void *buf, size_t len, bool ascii)
{
	const u8 *p = buf;
	for (size_t i = 0; i < len; i += 16) {
		char line[128];
		int n = lkpi_scnprintf(line, sizeof(line), "%s%s%04zx:", level, prefix_str, i);
		for (size_t j = i; j < i + 16 && j < len; j++)
			n += lkpi_scnprintf(line + n, sizeof(line) - n, " %02x", p[j]);
		printk("%s\n", line);
	}
}

void
dump_stack(void)
{
	lkpi_darwin_backtrace("pie-gpud: stack:\n");
}

void
dump_stack_lvl(const char *lvl)
{
	dump_stack();
}

void
lkpi_warn(const char *file, int line, const char *fmt, ...)
{
	char msg[256];
	va_list ap;
	va_start(ap, fmt);
	lkpi_vsnprintf(msg, sizeof(msg), fmt, ap);
	va_end(ap);
	char line_buf[400];
	lkpi_snprintf(line_buf, sizeof(line_buf), "pie-gpud: WARNING at %s:%d: %s\n", file, line, msg);
	lkpi_darwin_backtrace(line_buf);
}

void
lkpi_bug(const char *file, int line)
{
	char msg[200];
	lkpi_snprintf(msg, sizeof(msg), "pie-gpud: BUG at %s:%d", file, line);
	lkpi_darwin_panic(msg);
}

void
lkpi_panic(const char *fmt, ...)
{
	char msg[256];
	va_list ap;
	va_start(ap, fmt);
	lkpi_vsnprintf(msg, sizeof(msg), fmt, ap);
	va_end(ap);
	lkpi_darwin_panic(msg);
}

void
add_taint(unsigned flag, enum lockdep_ok lockdep_ok)
{
}

int
sysfs_emit(char *buf, const char *fmt, ...)
{
	va_list ap;
	va_start(ap, fmt);
	int n = lkpi_vscnprintf(buf, PAGE_SIZE, fmt, ap);
	va_end(ap);
	return n;
}

int
sysfs_emit_at(char *buf, int at, const char *fmt, ...)
{
	va_list ap;
	va_start(ap, fmt);
	int n = lkpi_vscnprintf(buf + at, PAGE_SIZE - at, fmt, ap);
	va_end(ap);
	return n;
}

void
seq_vprintf(struct seq_file *m, const char *fmt, va_list args)
{
	if (m->count < m->size)
		m->count += lkpi_vscnprintf(m->buf + m->count, m->size - m->count, fmt, args);
}

void
seq_printf(struct seq_file *m, const char *fmt, ...)
{
	va_list ap;
	va_start(ap, fmt);
	seq_vprintf(m, fmt, ap);
	va_end(ap);
}

void
seq_puts(struct seq_file *m, const char *s)
{
	seq_printf(m, "%s", s);
}

void
seq_putc(struct seq_file *m, char c)
{
	seq_printf(m, "%c", c);
}

int
seq_write(struct seq_file *m, const void *data, size_t len)
{
	if (m->count + len > m->size)
		return -1;
	memcpy(m->buf + m->count, data, len);
	m->count += len;
	return 0;
}

int
seq_buf_printf(struct seq_buf *s, const char *fmt, ...)
{
	va_list ap;
	va_start(ap, fmt);
	int n = 0;
	if (s->len < s->size)
		n = lkpi_vsnprintf(s->buffer + s->len, s->size - s->len, fmt, ap);
	va_end(ap);
	s->len += n;
	return s->len > s->size ? -1 : 0;
}

int
seq_buf_puts(struct seq_buf *s, const char *str)
{
	return seq_buf_printf(s, "%s", str);
}

int
seq_buf_putc(struct seq_buf *s, unsigned char c)
{
	return seq_buf_printf(s, "%c", c);
}

char *
dynamic_dname(char *buffer, int buflen, const char *fmt, ...)
{
	va_list ap;
	char temp[64];
	va_start(ap, fmt);
	int sz = lkpi_vsnprintf(temp, sizeof(temp), fmt, ap) + 1;
	va_end(ap);
	if (sz > (int)sizeof(temp) || sz > buflen)
		return ERR_PTR(-ENAMETOOLONG);
	buffer += buflen - sz;
	return memcpy(buffer, temp, sz);
}

const char *
lkpi_dev_name(const struct device *dev)
{
	return dev ? dev_name(dev) : "(no device)";
}

const char *
dev_driver_string(const struct device *dev)
{
	if (dev && dev->driver && dev->driver->name)
		return dev->driver->name;
	return dev ? dev_name(dev) : "";
}

int
dev_err_probe(const struct device *dev, int err, const char *fmt, ...)
{
	char msg[256];
	va_list ap;
	va_start(ap, fmt);
	lkpi_vsnprintf(msg, sizeof(msg), fmt, ap);
	va_end(ap);
	if (err != -EPROBE_DEFER)
		printk(KERN_ERR "%s: error %d: %s", lkpi_dev_name(dev), err, msg);
	return err;
}
