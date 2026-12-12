/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/IOKitLib.h>
#include <limits.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "lkpi/darwin.h"
#include "gpud.h"

struct tree_entry {
    struct tree_entry *next;
    io_registry_entry_t object;
    uint64_t id;
    unsigned int refs;
    CFMutableDictionaryRef properties;
    CFIndex count;
    const void **keys, **values;
};
static struct tree_entry *entries;
static pthread_mutex_t tree_lock = PTHREAD_MUTEX_INITIALIZER;
static int normalize_strings(struct tree_entry *entry)
{
    for (CFIndex i=0;i<entry->count;i++) {
        CFTypeRef value=entry->values[i];
        if (CFGetTypeID(value)!=CFStringGetTypeID()) continue;
        CFStringRef string=value;
        CFIndex length=CFStringGetLength(string),bytes=0;
        CFRange range=CFRangeMake(0,length);
        if (CFStringGetBytes(string,range,kCFStringEncodingUTF8,0,0,NULL,0,&bytes)!=length || bytes<0 || bytes>=INT_MAX) return -1;
        UInt8 *buffer=calloc(1,(size_t)bytes+1);
        if (!buffer) return -1;
        CFIndex written=0;
        int valid=CFStringGetBytes(string,range,kCFStringEncodingUTF8,0,0,buffer,bytes,&written)==length && written==bytes;
        CFDataRef data=valid?CFDataCreate(NULL,buffer,bytes+1):NULL;
        free(buffer);
        if (!data) return -1;
        CFDictionarySetValue(entry->properties,entry->keys[i],data);
        CFRelease(data);
    }
    CFDictionaryGetKeysAndValues(entry->properties,entry->keys,entry->values);
    return 0;
}
int gpud_test_registry_strings(void)
{
    struct tree_entry entry={0};
    const void *keys[3],*values[3];
    entry.keys=keys; entry.values=values; entry.count=3;
    entry.properties=CFDictionaryCreateMutable(NULL,0,&kCFTypeDictionaryKeyCallBacks,&kCFTypeDictionaryValueCallBacks);
    unsigned char raw[]={0x81,0,0xfe,0x12};
    CFDataRef data=CFDataCreate(NULL,raw,sizeof(raw));
    if (!entry.properties || !data) {
        fprintf(stderr,"pie-gpud: FAIL registry string test properties=%p data=%p expected both non-NULL\n",entry.properties,data);
        if (entry.properties) CFRelease(entry.properties);
        if (data) CFRelease(data);
        return 1;
    }
    CFDictionarySetValue(entry.properties,CFSTR("status"),CFSTR("disabled"));
    CFDictionarySetValue(entry.properties,CFSTR("compatible"),CFSTR("test,node"));
    CFDictionarySetValue(entry.properties,CFSTR("reg"),data);
    CFRelease(data);
    CFDictionaryGetKeysAndValues(entry.properties,keys,values);
    int error=normalize_strings(&entry),failed=error!=0;
    if (error) fprintf(stderr,"pie-gpud: FAIL registry normalization result=%d expected=0\n",error);
    const CFStringRef names[]={CFSTR("status"),CFSTR("compatible"),CFSTR("reg")};
    const unsigned char *expected[]={(const unsigned char *)"disabled",(const unsigned char *)"test,node",raw};
    const size_t sizes[]={9,10,4};
    for (unsigned int i=0;i<3;i++) {
        CFTypeRef value=CFDictionaryGetValue(entry.properties,names[i]);
        CFTypeID type=value?CFGetTypeID(value):0;
        CFIndex length=type==CFDataGetTypeID()?CFDataGetLength(value):-1;
        const UInt8 *bytes=length>=0?CFDataGetBytePtr(value):NULL;
        int valid=length==(CFIndex)sizes[i] && !memcmp(bytes,expected[i],sizes[i]);
        if (valid) continue;
        failed++;
        fprintf(stderr,"pie-gpud: FAIL registry property=%u type=%lu expected=%lu bytes=%ld expected=%zu actual=",i,type,CFDataGetTypeID(),length,sizes[i]);
        for (CFIndex j=0;j<length && j<32;j++) fprintf(stderr,"%02x",bytes[j]);
        fprintf(stderr," expected=");
        for (size_t j=0;j<sizes[i];j++) fprintf(stderr,"%02x",expected[i][j]);
        fputc('\n',stderr);
    }
    CFRelease(entry.properties);
    return failed;
}

static void *retain_entry(io_registry_entry_t object)
{
    if (!object)
        return NULL;
    uint64_t id;
    if (IORegistryEntryGetRegistryEntryID(object, &id)) {
        IOObjectRelease(object);
        return NULL;
    }
    pthread_mutex_lock(&tree_lock);
    for (struct tree_entry *e = entries; e; e = e->next)
        if (e->id == id) {
            e->refs++;
            pthread_mutex_unlock(&tree_lock);
            IOObjectRelease(object);
            return e;
        }
    struct tree_entry *e = calloc(1, sizeof(*e));
    if (!e)
        goto fail;
    if (IORegistryEntryCreateCFProperties(object, &e->properties, kCFAllocatorDefault, 0))
        goto fail;
    e->count = CFDictionaryGetCount(e->properties);
    e->keys = calloc((size_t)e->count + 1, sizeof(void *));
    e->values = calloc((size_t)e->count + 1, sizeof(void *));
    if (!e->keys || !e->values)
        goto fail;
    CFDictionaryGetKeysAndValues(e->properties, e->keys, e->values);
    if (normalize_strings(e)) goto fail;
    e->object = object;
    e->id = id;
    e->refs = 1;
    e->next = entries;
    entries = e;
    pthread_mutex_unlock(&tree_lock);
    return e;
fail:
    if (e) {
        if (e->properties)
            CFRelease(e->properties);
        free(e->keys);
        free(e->values);
        free(e);
    }
    pthread_mutex_unlock(&tree_lock);
    IOObjectRelease(object);
    return NULL;
}
void *lkpi_darwin_of_root(void)
{
    return retain_entry(IORegistryEntryFromPath(kIOMainPortDefault, "IODeviceTree:/"));
}
int lkpi_darwin_of_children(void *entry, int (*add)(void *context, void *child), void *context)
{
    struct tree_entry *e = entry;
    io_iterator_t iterator;
    if (!e || !add || IORegistryEntryGetChildIterator(e->object, kIODeviceTreePlane, &iterator))
        return -1;
    io_registry_entry_t child;
    int count = 0;
    while ((child = IOIteratorNext(iterator))) {
        void *retained = retain_entry(child);
        if (!retained || add(context, retained)) break;
        count++;
    }
    IOObjectRelease(iterator);
    return count;
}
void lkpi_darwin_of_put(void *entry)
{
    struct tree_entry *e = entry;
    if (!e)
        return;
    pthread_mutex_lock(&tree_lock);
    if (--e->refs) {
        pthread_mutex_unlock(&tree_lock);
        return;
    }
    struct tree_entry **p = &entries;
    while (*p && *p != e)
        p = &(*p)->next;
    if (*p)
        *p = e->next;
    pthread_mutex_unlock(&tree_lock);
    IOObjectRelease(e->object);
    CFRelease(e->properties);
    free(e->keys);
    free(e->values);
    free(e);
}
void lkpi_darwin_of_name(void *entry, char *buf, int size)
{
    if (size <= 0)
        return;
    struct tree_entry *e = entry;
    io_string_t path;
    io_name_t name;
    buf[0] = 0;
    if (!e)
        return;
    if (!IORegistryEntryGetPath(e->object, kIODeviceTreePlane, path)) {
        const char *last = strrchr(path, '/');
        strlcpy(buf, last ? last + 1 : path, (size_t)size);
    } else if (!IORegistryEntryGetNameInPlane(e->object, kIODeviceTreePlane, name)) {
        strlcpy(buf, name, (size_t)size);
    }
}
int lkpi_darwin_of_prop(void *entry, int index, char *name, int size, const void **value, int *length)
{
    struct tree_entry *e = entry;
    if (!e || index < 0 || index >= e->count || size <= 0)
        return -1;
    CFStringRef key = e->keys[index];
    if (CFGetTypeID(key) != CFStringGetTypeID() ||
        !CFStringGetCString(key, name, size, kCFStringEncodingUTF8))
        return -1;
    CFTypeRef data = e->values[index];
    *value = "";
    *length = 0;
    if (CFGetTypeID(data) == CFDataGetTypeID()) {
        CFIndex n = CFDataGetLength(data);
        if (n > INT_MAX)
            return -1;
        *value = CFDataGetBytePtr(data);
        *length = (int)n;
    }
    return 0;
}
void *lkpi_darwin_service(void *entry)
{
    struct tree_entry *e = entry;
    if (!e)
        return NULL;
    pthread_mutex_lock(&tree_lock);
    e->refs++;
    pthread_mutex_unlock(&tree_lock);
    return e;
}
void lkpi_darwin_service_release(void *service) { lkpi_darwin_of_put(service); }

const char *gpud_service_path(void *service, char *path, unsigned long size)
{
    struct tree_entry *entry = service;
    io_string_t value;
    if (!entry || IORegistryEntryGetPath(entry->object, kIODeviceTreePlane, value)) return NULL;
    if (strlen(value) >= size) return NULL;
    strlcpy(path, value, size);
    return path;
}

int lkpi_darwin_irq_count(void *service)
{
    char path[GPUD_PLATFORM_PATH_SIZE];
    if (!gpud_service_path(service, path, sizeof(path))) return 0;
    return gpud_platform_irq_count(path);
}
void *lkpi_darwin_irq_attach(void *service, int source, void (*fn)(void *), void *arg, const char *name)
{
    char path[GPUD_PLATFORM_PATH_SIZE];
    if (!gpud_service_path(service, path, sizeof(path))) return NULL;
    return gpud_platform_irq_attach(path, source, fn, arg, name);
}
int lkpi_darwin_mem_range(void *service, int index, lkpi_u64 *pa, lkpi_u64 *len)
{
    char path[GPUD_PLATFORM_PATH_SIZE];
    if (!gpud_service_path(service, path, sizeof(path))) return -1;
    return gpud_platform_mem_range(path, index, pa, len);
}
int lkpi_darwin_dma_reach(void *service, lkpi_u64 *reach)
{
    *reach = 0;
    char path[GPUD_PLATFORM_PATH_SIZE];
    if (!gpud_service_path(service, path, sizeof(path))) return -1;
    return gpud_platform_dma_reach(path, reach);
}
