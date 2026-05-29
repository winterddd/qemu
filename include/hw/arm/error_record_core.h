#ifndef ERROR_RECORD_CORE_H
#define ERROR_RECORD_CORE_H

#include "qemu/osdep.h"
#include "qemu/typedefs.h"
#include "hw/arm/error_record.h"

#define MAX_CPUS 256
#define CORE_ERROR_RECORDS_PER_CPU 2

/*
 * Default RAS PPI intids used by the virt machine to wire FHI / ERI
 * outputs into the per-CPU GIC PPI inputs. ARM does not mandate fixed
 * PPI numbers for RAS, so these are chosen to match what the AEST table
 * advertises (see hw/acpi/aest.c).
 */
#define CORE_RAS_FHI_PPI_INTID  17
#define CORE_RAS_ERI_PPI_INTID  18

/* ERXPFGCTL_EL1 bit definitions (subset used by the model) */
#define ERXPFGCTL_CDNEN         (1ULL << 31)
#define ERXPFGCTL_UC            (1ULL << 6)
#define ERXPFGCTL_UEU           (1ULL << 5)
#define ERXPFGCTL_CE            (1ULL << 0)

/*
 * Per-CPU on-core RAS state.
 * ARM RAS extension defines system registers (ERRIDR_EL1, ERRSELR_EL1,
 * ERXFR_EL1, ERXCTLR_EL1, ERXSTATUS_EL1, ERXADDR_EL1, ERXMISC0_EL1,
 * ERXMISC1_EL1, ERXPFGF_EL1, ERXPFGCTL_EL1, ERXPFGCDN_EL1) accessed
 * via MRS/MSR instructions. Unlike MMIO-based error records, these are
 * per-CPU and selected via ERRSELR_EL1.
 */
typedef struct ErrorRecordCoreState {
    /* Current selected error record index (ERRSELR_EL1) */
    uint64_t errselr;
    /* Error record group for this CPU */
    ErrorRecordGroup group;

    /* Per-CPU FHI (Fault Handling) / ERI (Error Recovery) PPI output lines
     * connected to the GIC. NULL until error_record_core_connect_irqs() is
     * called by the machine code. */
    qemu_irq fhi_irq;
    qemu_irq eri_irq;

    /* Pseudo-fault generation countdown timer. Armed by writing
     * ERXPFGCDN_EL1 with ERXPFGCTL_EL1.CDNEN=1; on expiry the selected
     * record's status is updated and FHI/ERI is asserted. */
    QEMUTimer *cdn_timer;
    int cdn_active_record;
} ErrorRecordCoreState;

typedef struct ErrorRecordCoreGlobalState {
    ErrorRecordCoreState cpu_state[MAX_CPUS];
    int num_cpus;
    int records_per_cpu;
} ErrorRecordCoreGlobalState;

/**
 * error_record_core_register_cpus - Register on-core RAS system registers
 * for all CPUs.
 *
 * This function creates the global state and registers ARMCPRegInfo
 * entries for each CPU so that MRS/MSR to ERRIDR_EL1, ERRSELR_EL1,
 * ERXFR_EL1, etc. are intercepted and handled.
 *
 * @num_cpus: number of CPUs in the system
 * @records_per_cpu: number of error records per CPU
 */
void error_record_core_register_cpus(int num_cpus, int records_per_cpu);

/**
 * error_record_core_connect_irqs - Connect a CPU's FHI / ERI output lines
 * to the corresponding GIC PPI inputs. Must be called after the GIC has
 * been realized.
 *
 * @cpu_idx: CPU index
 * @fhi_irq: GIC PPI input for the Fault Handling Interrupt
 * @eri_irq: GIC PPI input for the Error Recovery Interrupt
 */
void error_record_core_connect_irqs(int cpu_idx, qemu_irq fhi_irq,
                                    qemu_irq eri_irq);

/**
 * Get the global core RAS state (for external injection use).
 */
ErrorRecordCoreGlobalState *error_record_core_get_state(void);

#endif /* ERROR_RECORD_CORE_H */
