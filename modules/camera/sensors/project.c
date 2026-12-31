#define OSSI_NFC_CHIPSET "SN100T"
// SPDX-License-Identifier: GPL-2.0
/* PEYM00 subset of oplus_project/mtk/oplus_project.c. The stock sensor
 * HAL reads both names and publishes the result to libcameracustom. */
#include <linux/module.h>
#include <linux/proc_fs.h>
#include <linux/seq_file.h>
#include <linux/of.h>

static struct proc_dir_entry *project_dir;

static int project_show(struct seq_file *s, void *v)
{
	seq_puts(s, "21061");
	return 0;
}

/* Oplus oplus_nfc.c reads chipset-<project> from the board DTS.
 * This project-only module is also used on boot DTBs without nfc_chipset.
 */
#ifdef OSSI_NFC_CHIPSET
static struct proc_dir_entry *nfc_dir;

static int chipset_show(struct seq_file *s, void *v)
{
	seq_puts(s, OSSI_NFC_CHIPSET);
	return 0;
}
#endif

static int __init project_init(void)
{
	if (!of_machine_is_compatible("oplus,ossi"))
		return -ENODEV;
	project_dir = proc_mkdir("oplusVersion", NULL);
	if (!project_dir)
		return -EBUSY;
	if (!proc_create_single("prjName", 0444, project_dir, project_show) ||
	    !proc_create_single("prjVersion", 0444, project_dir, project_show)) {
		proc_remove(project_dir);
		return -ENOMEM;
	}
#ifdef OSSI_NFC_CHIPSET
	nfc_dir = proc_mkdir("oplus_nfc", NULL);
	if (!nfc_dir || !proc_create_single("chipset", 0444, nfc_dir, chipset_show)) {
		proc_remove(nfc_dir);
		proc_remove(project_dir);
		return -ENOMEM;
	}
#endif
	return 0;
}

static void __exit project_exit(void)
{
#ifdef OSSI_NFC_CHIPSET
	proc_remove(nfc_dir);
#endif
	proc_remove(project_dir);
}
module_init(project_init);
module_exit(project_exit);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("Oplus PEYM00 project identification for board HALs");
