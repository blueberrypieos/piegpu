/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */

#ifndef _LINUX_COMPILER_TYPES_H
#define _LINUX_COMPILER_TYPES_H

#ifndef __ASSEMBLY__

#define __user
#define __kernel
#define __iomem
#define __force
#define __nocast
#define __safe
#define __private
#define __rcu
#define __percpu
#define __bitwise
#define __data_racy
#define ACCESS_PRIVATE(p, member) ((p)->member)
#define __must_hold(x)
#define __acquires(x)
#define __releases(x)
#define __acquire(x) (void)0
#define __release(x) (void)0
#define __cond_lock(x, c) (c)
#define __cond_acquires(x)
#define __context__(...)

#define __always_inline		inline __attribute__((__always_inline__))
#define noinline		__attribute__((__noinline__))
#define __noinline		noinline
#define __cold			__attribute__((__cold__))
#define __hot			__attribute__((__hot__))
#define __printf(a, b)		__attribute__((__format__(printf, a, b)))
#define __scanf(a, b)		__attribute__((__format__(scanf, a, b)))
#define __aligned(x)		__attribute__((__aligned__(x)))
#define __aligned_largest	__attribute__((__aligned__))
#define __packed		__attribute__((__packed__))
#define __maybe_unused		__attribute__((__unused__))
#define __always_unused		__attribute__((__unused__))
#define __used			__attribute__((__used__))
#define __weak			__attribute__((__weak__))
#define __section(s)
#define __must_check		__attribute__((__warn_unused_result__))
#define __malloc		__attribute__((__malloc__))
#define __alloc_size(x, ...)	__attribute__((__alloc_size__(x, ## __VA_ARGS__)))
#define __realloc_size(x, ...)	__attribute__((__alloc_size__(x, ## __VA_ARGS__)))
#define __assume_aligned(a, ...) __attribute__((__assume_aligned__(a, ## __VA_ARGS__)))
#define __noreturn		__attribute__((__noreturn__))
#define __pure			__attribute__((__pure__))
#define __attribute_const__	__attribute__((__const__))
#define __deprecated
#define __visible
#define __flatten		__attribute__((__flatten__))
#define __mode(x)		__attribute__((__mode__(x)))
#define __cleanup(func)		__attribute__((__cleanup__(func)))
#define __nonstring
#define __counted_by(member)
#define __counted_by_le(member)
#define __counted_by_be(member)
#define __counted_by_ptr(member)
#define __sized_by(member)
#define __randomize_layout
#define __no_randomize_layout
#define randomized_struct_fields_start	struct {
#define randomized_struct_fields_end	};
#define __designated_init
#define __latent_entropy
#define __nocfi
#define __noscs
#define notrace
#define __notrace_funcgraph
#define __no_kcsan
#define __no_sanitize_address
#define __no_sanitize_thread
#define __no_sanitize_undefined
#define __no_sanitize_or_inline	__always_inline
#define __no_profile
#define __noclone
#define __naked			__attribute__((__naked__))
#define __gnu_inline		__attribute__((__gnu_inline__))
#define __inline_maybe_unused
#define __init
#define __exit
#define __initdata
#define __initconst
#define __exitdata
#define __ref
#define __refdata
#define __read_mostly
#define __ro_after_init
#define __cacheline_aligned	__aligned(64)
#define __cacheline_aligned_in_smp __aligned(64)
#define ____cacheline_aligned	__aligned(64)
#define ____cacheline_aligned_in_smp __aligned(64)
#define __nostackprotector
#define __no_stack_protector
#define __disable_sanitizer_instrumentation
#define __alias(symbol)		__attribute__((__alias__(#symbol)))
#define __copy(symbol)
#define __no_context_analysis
#define __uninitialized

#ifndef fallthrough
#define fallthrough		__attribute__((__fallthrough__))
#endif

#define __same_type(a, b) __builtin_types_compatible_p(typeof(a), typeof(b))
#define __is_constexpr(x) __builtin_constant_p(x)
#define __native_word(t) \
	(sizeof(t) == sizeof(char) || sizeof(t) == sizeof(short) || \
	 sizeof(t) == sizeof(int) || sizeof(t) == sizeof(long))

#define __scalar_type_to_expr_cases(type) \
		unsigned type:	(unsigned type)0, \
		signed type:	(signed type)0
#define __unqual_scalar_typeof(x) typeof( \
		_Generic((x), \
			 char:	(char)0, \
			 __scalar_type_to_expr_cases(char), \
			 __scalar_type_to_expr_cases(short), \
			 __scalar_type_to_expr_cases(int), \
			 __scalar_type_to_expr_cases(long), \
			 __scalar_type_to_expr_cases(long long), \
			 default: (x)))
#define TYPEOF_UNQUAL(exp) __unqual_scalar_typeof(exp)

#define __compiletime_assert(condition, msg, prefix, suffix) do { } while (0)
#define compiletime_assert(condition, msg) do { } while (0)
#define compiletime_assert_atomic_type(t) \
	compiletime_assert(__native_word(t), "Need native word sized stores/loads for atomicity.")
#define __compiletime_error(msg)
#define __compiletime_warning(msg)

#define __diag_push()
#define __diag_pop()
#define __diag_ignore(compiler, version, option, comment)
#define __diag_ignore_all(option, comment)
#define __diag_GCC(version, severity, string)
#define __diag_clang(version, severity, string)
#define __diag_error(compiler, version, option, comment)
#define __diag_warn(compiler, version, option, comment)

#endif
#endif
