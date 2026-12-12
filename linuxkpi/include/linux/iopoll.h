/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */

#ifndef LKPI_IOPOLL_H
#define LKPI_IOPOLL_H
#include <linux/io.h>
#include <linux/ktime.h>
#include <linux/delay.h>
#include "gpud_io.h"

#define lkpi_read_poll(op,address,value,condition,interval,timeout,atomic) ({ \
    u64 _lkpi_limit=(timeout),_lkpi_delay=(interval); \
    int _lkpi_result=-EINVAL; \
    if (_lkpi_limit && _lkpi_limit<=(u64)-1/1000) { \
        u64 _lkpi_start=ktime_get_raw_ns(); \
        _lkpi_limit*=1000; \
        _lkpi_result=-ETIMEDOUT; \
        for (;;) { \
            (value)=op(address); \
            int _lkpi_error=lkpi_darwin_io_status(); \
            if (_lkpi_error) { _lkpi_result=_lkpi_error; break; } \
            if (condition) { _lkpi_result=0; break; } \
            if (ktime_get_raw_ns()-_lkpi_start>=_lkpi_limit) break; \
            if (_lkpi_delay) { \
                if (atomic) udelay(_lkpi_delay); \
                else usleep_range(_lkpi_delay,_lkpi_delay); \
            } \
        } \
    } \
    _lkpi_result; \
})
#define readl_poll_timeout(a,v,c,s,t) lkpi_read_poll(readl,a,v,c,s,t,0)
#define readl_relaxed_poll_timeout(a,v,c,s,t) lkpi_read_poll(readl_relaxed,a,v,c,s,t,0)
#define readl_poll_timeout_atomic(a,v,c,s,t) lkpi_read_poll(readl,a,v,c,s,t,1)
#define readl_relaxed_poll_timeout_atomic(a,v,c,s,t) lkpi_read_poll(readl_relaxed,a,v,c,s,t,1)
#endif
