/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef OSSI_MD1_POWER_H
#define OSSI_MD1_POWER_H

int md1_attach(void __iomem *spm, void __iomem *infra);
int md1_restore_rails(void);
int md1_gate(bool on);

#endif
