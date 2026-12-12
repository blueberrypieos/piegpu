/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */

#ifndef _LKPI_FILE_H
#define _LKPI_FILE_H

#ifdef __cplusplus
extern "C" {
#endif

void lkpi_task_enter(void);
void lkpi_task_leave(void);

struct lkpi_restart {
	void *file;
	unsigned int cmd;
	int keep;
	unsigned long long when;
	union {
		struct {
			unsigned int restarts;
			unsigned int in_type;
			unsigned int in_sequence;
			unsigned int type;
			unsigned int sequence;
		} vblank;
		struct {
			unsigned int handle;
			unsigned long long timeout_ns;
			unsigned long long deadline;
		} wait_bo;
	};
};
struct lkpi_restart *lkpi_task_restart(void);

struct lkpi_poller {
	struct lkpi_poller *next, **prevp;
	int kind;
	void *poller;
};

void lkpi_file_get(void *file);
void lkpi_file_put(void *file);
long lkpi_file_ioctl(void *file, unsigned int linux_cmd, void *data);
unsigned int lkpi_file_poll(void *file, unsigned int linux_events);
void lkpi_file_add_poller(void *file, struct lkpi_poller *p);
void lkpi_file_remove_poller(void *file, struct lkpi_poller *p);
long lkpi_file_read(void *file, void *ubuf, unsigned long len);

unsigned long long lkpi_fds_refused(void);
unsigned int lkpi_file_flags(void *file);
void lkpi_file_set_nonblock(void *file, int on);

int gpud_drm_file_open(void *minor, void **filep);

int lkpi_files_open(void);

#ifdef __cplusplus
}
#endif

#endif
