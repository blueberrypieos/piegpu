/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef LKPI_ADRENO_H
#define LKPI_ADRENO_H
#ifdef __cplusplus
extern "C" {
#endif
enum lkpi_adreno_space {
	LKPI_ADRENO_DRIVER,
	LKPI_ADRENO_CLIENT,
	LKPI_ADRENO_GMU,
};
int lkpi_adreno_ready(void);
int lkpi_adreno_zap_start(void);
void lkpi_adreno_report_fault(void);
int lkpi_adreno_power(int on);
_Bool lkpi_adreno_powered(void);
int lkpi_adreno_power_end(void);
void lkpi_adreno_domains_free(void);
int lkpi_adreno_table_set(enum lkpi_adreno_space space, unsigned long long table);
int lkpi_adreno_table_flush(enum lkpi_adreno_space space);
int lkpi_adreno_firmware(const char *name, void **data, unsigned long *size);
int lkpi_adreno_reach(unsigned long long physical, unsigned long length, unsigned long long *bus);
#ifdef __cplusplus
}
#endif
#endif
