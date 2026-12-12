/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef GPUD_REGISTRY_H
#define GPUD_REGISTRY_H
static inline int gpud_status_available(int present,const char *value,int length)
{
    if (!present) return 1;
    if (!value || length<3 || value[0]!='o' || value[1]!='k') return 0;
    return value[2]==0 || (length>=5 && value[2]=='a' && value[3]=='y' && value[4]==0);
}
#endif
