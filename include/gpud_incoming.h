/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef GPUD_INCOMING_H
#define GPUD_INCOMING_H
struct gpud_incoming_span {
    unsigned int words,walked,control,ended;
    unsigned int first[4],first_count;
};
typedef unsigned int (*gpud_incoming_read)(void *context,unsigned int index);
static inline unsigned int gpud_incoming_limit(const unsigned int *heads,unsigned int count,
    unsigned int head,unsigned int limit)
{
    for (unsigned int i=0;i<count;i++)
        if (heads[i]>head && heads[i]<limit) limit=heads[i];
    return limit;
}
static inline struct gpud_incoming_span gpud_incoming_span(gpud_incoming_read read_word,
    void *context,unsigned int head,unsigned int limit,unsigned int gen6)
{
    struct gpud_incoming_span span={0};
    if (head>=limit) return span;
    span.words=limit-head;
    while (span.walked<span.words) {
        span.control=read_word(context,head+span.walked);
        if (span.first_count<4) span.first[span.first_count++]=span.control;
        if (span.control&(1U<<31)) {
            span.words=span.walked+1;
            span.ended=1;
            break;
        }
        unsigned int step=(span.control>>24)&63;
        if (!step || step>span.words-span.walked || (!gen6 && !(span.control&(1U<<30)))) break;
        span.walked+=step;
    }
    return span;
}
#endif
