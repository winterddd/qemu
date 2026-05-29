/*
 * ARM On-Core RAS (Error Record) System Register Emulation
 *
 * Implements ARM RAS extension system registers:
 *   ERRIDR_EL1, ERRSELR_EL1, ERXFR_EL1, ERXCTLR_EL1, ERXSTATUS_EL1,
 *   ERXADDR_EL1, ERXMISC0_EL1, ERXMISC1_EL1, ERXPFGF_EL1, ERXPFGCTL_EL1,
 *   ERXPFGCDN_EL1
 *
 * These are per-CPU system registers accessed via MRS/MSR instructions,
 * unlike MMIO-based error records (DRAM/CMN) which are memory-mapped.
 *
 * Copyright (c) 2025 Alibaba Group
 * Written by Ruidong Tian
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "qemu/osdep.h"
#include "qemu/log.h"
#include "qemu/timer.h"
#include "hw/irq.h"
#include "hw/arm/error_record_core.h"
#include "target/arm/cpregs.h"
#include "cpu.h"

#define ERROR_RECORD_CORE_LOG(fmt, ...) \
    qemu_log("%s: " fmt "\n", __func__, ## __VA_ARGS__)

/* Global state for all CPUs' on-core RAS registers */
static ErrorRecordCoreGlobalState *g_core_ras_state;

static inline ErrorRecordCoreState *get_core_state(CPUARMState *env)
{
    int cpu_idx = env_cpu(env)->cpu_index;

    if (!g_core_ras_state || cpu_idx >= g_core_ras_state->num_cpus) {
        return NULL;
    }
    return &g_core_ras_state->cpu_state[cpu_idx];
}

/*
 * Pseudo-fault countdown timer expiry callback.
 *
 * On expiry we synthesize an error in the previously selected record
 * (cdn_active_record) according to ERXPFGCTL_EL1 bits, then raise the
 * appropriate per-CPU PPI:
 *   - FHI is asserted whenever a new error becomes pending (status.V=1).
 *   - ERI is additionally asserted for an uncorrected/unrecoverable error.
 */
static void core_ras_cdn_timer_cb(void *opaque)
{
    ErrorRecordCoreState *cs = opaque;
    ErrorRecord *rec;
    uint64_t pfgctl;
    int sel = cs->cdn_active_record;

    if (sel < 0 || sel >= cs->group.count) {
        return;
    }
    rec = &cs->group.records[sel];
    pfgctl = rec->inj.pfgctl;

    /* Mark the record valid; uncorrected / corrected per ERXPFGCTL bits. */
    rec->status.value |= ERR_STATUS_V;
    if (pfgctl & (ERXPFGCTL_UC | ERXPFGCTL_UEU)) {
        rec->status.value |= ERR_STATUS_UE;
    }
    if (pfgctl & ERXPFGCTL_CE) {
        /* Set CE counter (bits[25:24]) to 0b01 = first CE */
        rec->status.value |= (1ULL << 24);
    }

    ERROR_RECORD_CORE_LOG("cdn fired sel=%d status=0x%lx pfgctl=0x%lx",
                          sel, (unsigned long)rec->status.value,
                          (unsigned long)pfgctl);

    /* FHI for any new pending error; ERI additionally for UE. */
    if (cs->fhi_irq && (rec->control.fi)) {
        qemu_set_irq(cs->fhi_irq, 1);
    }
    if ((rec->status.value & ERR_STATUS_UE) && cs->eri_irq) {
        qemu_set_irq(cs->eri_irq, 1);
    }
}

/* Lower FHI/ERI for this CPU when no record still has status.V set. */
static void core_ras_update_irq(ErrorRecordCoreState *cs)
{
    bool any_v = false;
    bool any_ue = false;
    int i;

    for (i = 0; i < cs->group.count; i++) {
        uint64_t st = cs->group.records[i].status.value;
        if (st & ERR_STATUS_V) {
            any_v = true;
            if (st & ERR_STATUS_UE) {
                any_ue = true;
            }
        }
    }
    if (cs->fhi_irq) {
        qemu_set_irq(cs->fhi_irq, any_v ? 1 : 0);
    }
    if (cs->eri_irq) {
        qemu_set_irq(cs->eri_irq, any_ue ? 1 : 0);
    }
}

/*
 * ERRIDR_EL1 - Error Record ID Register (read-only)
 * Returns the number of error records implemented by this node.
 */
static uint64_t erridr_el1_read(CPUARMState *env, const ARMCPRegInfo *ri)
{
    ErrorRecordCoreState *cs = get_core_state(env);

    if (!cs) {
        return 0;
    }
    ERROR_RECORD_CORE_LOG("cpu%d: ERRIDR_EL1 read -> %d records",
                          env_cpu(env)->cpu_index, cs->group.count);
    /* ERRIDR_EL1[15:0] = NUM, number of error records */
    return cs->group.count;
}

/*
 * ERRSELR_EL1 - Error Record Select Register
 * Selects which error record is accessed by the ERX* registers.
 */
static uint64_t errselr_el1_read(CPUARMState *env, const ARMCPRegInfo *ri)
{
    ErrorRecordCoreState *cs = get_core_state(env);

    if (!cs) {
        return 0;
    }
    ERROR_RECORD_CORE_LOG("cpu%d: ERRSELR_EL1 read -> %lu",
                          env_cpu(env)->cpu_index, (unsigned long)cs->errselr);
    return cs->errselr;
}

static void errselr_el1_write(CPUARMState *env, const ARMCPRegInfo *ri,
                              uint64_t value)
{
    ErrorRecordCoreState *cs = get_core_state(env);

    if (!cs) {
        return;
    }
    /* Only bits [15:0] are used, and value must be < count */
    cs->errselr = value & 0xFFFF;
    ERROR_RECORD_CORE_LOG("cpu%d: ERRSELR_EL1 write <- %lu",
                          env_cpu(env)->cpu_index, (unsigned long)cs->errselr);
}

/*
 * ERXFR_EL1 - Selected Error Record Feature Register (read-only)
 */
static uint64_t erxfr_el1_read(CPUARMState *env, const ARMCPRegInfo *ri)
{
    ErrorRecordCoreState *cs = get_core_state(env);
    int sel;

    if (!cs) {
        return 0;
    }
    sel = cs->errselr;
    if (sel >= cs->group.count) {
        return 0;
    }
    ERROR_RECORD_CORE_LOG("cpu%d: ERXFR_EL1 read sel=%d -> 0x%lx",
                          env_cpu(env)->cpu_index, sel,
                          (unsigned long)cs->group.records[sel].fr.value);
    return cs->group.records[sel].fr.value;
}

/*
 * ERXCTLR_EL1 - Selected Error Record Control Register
 */
static uint64_t erxctlr_el1_read(CPUARMState *env, const ARMCPRegInfo *ri)
{
    ErrorRecordCoreState *cs = get_core_state(env);
    int sel;

    if (!cs) {
        return 0;
    }
    sel = cs->errselr;
    if (sel >= cs->group.count) {
        return 0;
    }
    ERROR_RECORD_CORE_LOG("cpu%d: ERXCTLR_EL1 read sel=%d -> 0x%lx",
                          env_cpu(env)->cpu_index, sel,
                          (unsigned long)cs->group.records[sel].control.value);
    return cs->group.records[sel].control.value;
}

static void erxctlr_el1_write(CPUARMState *env, const ARMCPRegInfo *ri,
                              uint64_t value)
{
    ErrorRecordCoreState *cs = get_core_state(env);
    int sel;

    if (!cs) {
        return;
    }
    sel = cs->errselr;
    if (sel >= cs->group.count) {
        return;
    }
    cs->group.records[sel].control.value = value & RERI_CTRL_MASK;
    ERROR_RECORD_CORE_LOG("cpu%d: ERXCTLR_EL1 write sel=%d <- 0x%lx",
                          env_cpu(env)->cpu_index, sel, (unsigned long)value);
}

/*
 * ERXSTATUS_EL1 - Selected Error Record Status Register
 * Write-one-to-clear for status bits.
 */
static uint64_t erxstatus_el1_read(CPUARMState *env, const ARMCPRegInfo *ri)
{
    ErrorRecordCoreState *cs = get_core_state(env);
    int sel;

    if (!cs) {
        return 0;
    }
    sel = cs->errselr;
    if (sel >= cs->group.count) {
        return 0;
    }
    ERROR_RECORD_CORE_LOG("cpu%d: ERXSTATUS_EL1 read sel=%d -> 0x%lx",
                          env_cpu(env)->cpu_index, sel,
                          (unsigned long)cs->group.records[sel].status.value);
    return cs->group.records[sel].status.value;
}

static void erxstatus_el1_write(CPUARMState *env, const ARMCPRegInfo *ri,
                                uint64_t value)
{
    ErrorRecordCoreState *cs = get_core_state(env);
    int sel;

    if (!cs) {
        return;
    }
    sel = cs->errselr;
    if (sel >= cs->group.count) {
        return;
    }
    /* Write-one-to-clear semantics for W1TC bits */
    cs->group.records[sel].status.value &= ~(value & ERR_STATUS_W1TC);
    ERROR_RECORD_CORE_LOG("cpu%d: ERXSTATUS_EL1 write sel=%d W1C 0x%lx -> 0x%lx",
                          env_cpu(env)->cpu_index, sel,
                          (unsigned long)value,
                          (unsigned long)cs->group.records[sel].status.value);

    /* If software cleared the V bit, re-evaluate FHI/ERI line state. */
    core_ras_update_irq(cs);
}

/*
 * ERXADDR_EL1 - Selected Error Record Address Register
 */
static uint64_t erxaddr_el1_read(CPUARMState *env, const ARMCPRegInfo *ri)
{
    ErrorRecordCoreState *cs = get_core_state(env);
    int sel;
    uint64_t val;

    if (!cs) {
        return 0;
    }
    sel = cs->errselr;
    if (sel >= cs->group.count) {
        return 0;
    }
    val = cs->group.records[sel].addr;
    ERROR_RECORD_CORE_LOG("cpu%d: ERXADDR_EL1 read sel=%d -> 0x%lx",
                          env_cpu(env)->cpu_index, sel, (unsigned long)val);
    return val;
}

static void erxaddr_el1_write(CPUARMState *env, const ARMCPRegInfo *ri,
                              uint64_t value)
{
    ErrorRecordCoreState *cs = get_core_state(env);
    int sel;

    if (!cs) {
        return;
    }
    sel = cs->errselr;
    if (sel >= cs->group.count) {
        return;
    }
    cs->group.records[sel].addr = value;
    ERROR_RECORD_CORE_LOG("cpu%d: ERXADDR_EL1 write sel=%d <- 0x%lx",
                          env_cpu(env)->cpu_index, sel, (unsigned long)value);
}

/*
 * ERXMISC0_EL1 - Selected Error Record Miscellaneous Register 0
 */
static uint64_t erxmisc0_el1_read(CPUARMState *env, const ARMCPRegInfo *ri)
{
    ErrorRecordCoreState *cs = get_core_state(env);
    int sel;
    uint64_t val;

    if (!cs) {
        return 0;
    }
    sel = cs->errselr;
    if (sel >= cs->group.count) {
        return 0;
    }
    val = cs->group.records[sel].misc[0];
    ERROR_RECORD_CORE_LOG("cpu%d: ERXMISC0_EL1 read sel=%d -> 0x%lx",
                          env_cpu(env)->cpu_index, sel, (unsigned long)val);
    return val;
}

static void erxmisc0_el1_write(CPUARMState *env, const ARMCPRegInfo *ri,
                               uint64_t value)
{
    ErrorRecordCoreState *cs = get_core_state(env);
    int sel;

    if (!cs) {
        return;
    }
    sel = cs->errselr;
    if (sel >= cs->group.count) {
        return;
    }
    cs->group.records[sel].misc[0] = value;
    ERROR_RECORD_CORE_LOG("cpu%d: ERXMISC0_EL1 write sel=%d <- 0x%lx",
                          env_cpu(env)->cpu_index, sel, (unsigned long)value);
}

/*
 * ERXMISC1_EL1 - Selected Error Record Miscellaneous Register 1
 */
static uint64_t erxmisc1_el1_read(CPUARMState *env, const ARMCPRegInfo *ri)
{
    ErrorRecordCoreState *cs = get_core_state(env);
    int sel;
    uint64_t val;

    if (!cs) {
        return 0;
    }
    sel = cs->errselr;
    if (sel >= cs->group.count) {
        return 0;
    }
    val = cs->group.records[sel].misc[1];
    ERROR_RECORD_CORE_LOG("cpu%d: ERXMISC1_EL1 read sel=%d -> 0x%lx",
                          env_cpu(env)->cpu_index, sel, (unsigned long)val);
    return val;
}

static void erxmisc1_el1_write(CPUARMState *env, const ARMCPRegInfo *ri,
                               uint64_t value)
{
    ErrorRecordCoreState *cs = get_core_state(env);
    int sel;

    if (!cs) {
        return;
    }
    sel = cs->errselr;
    if (sel >= cs->group.count) {
        return;
    }
    cs->group.records[sel].misc[1] = value;
    ERROR_RECORD_CORE_LOG("cpu%d: ERXMISC1_EL1 write sel=%d <- 0x%lx",
                          env_cpu(env)->cpu_index, sel, (unsigned long)value);
}

/*
 * ERXPFGF_EL1 - Selected Error Record Pseudo-Fault Generation Feature (RO)
 */
static uint64_t erxpfgf_el1_read(CPUARMState *env, const ARMCPRegInfo *ri)
{
    ErrorRecordCoreState *cs = get_core_state(env);
    int sel;
    uint64_t val;

    if (!cs) {
        return 0;
    }
    sel = cs->errselr;
    if (sel >= cs->group.count) {
        return 0;
    }
    val = cs->group.records[sel].inj.pfgf;
    ERROR_RECORD_CORE_LOG("cpu%d: ERXPFGF_EL1 read sel=%d -> 0x%lx",
                          env_cpu(env)->cpu_index, sel, (unsigned long)val);
    return val;
}

/*
 * ERXPFGCTL_EL1 - Selected Error Record Pseudo-Fault Generation Control
 */
static uint64_t erxpfgctl_el1_read(CPUARMState *env, const ARMCPRegInfo *ri)
{
    ErrorRecordCoreState *cs = get_core_state(env);
    int sel;
    uint64_t val;

    if (!cs) {
        return 0;
    }
    sel = cs->errselr;
    if (sel >= cs->group.count) {
        return 0;
    }
    val = cs->group.records[sel].inj.pfgctl;
    ERROR_RECORD_CORE_LOG("cpu%d: ERXPFGCTL_EL1 read sel=%d -> 0x%lx",
                          env_cpu(env)->cpu_index, sel, (unsigned long)val);
    return val;
}

static void erxpfgctl_el1_write(CPUARMState *env, const ARMCPRegInfo *ri,
                                uint64_t value)
{
    ErrorRecordCoreState *cs = get_core_state(env);
    int sel;

    if (!cs) {
        return;
    }
    sel = cs->errselr;
    if (sel >= cs->group.count) {
        return;
    }
    cs->group.records[sel].inj.pfgctl = value;
    ERROR_RECORD_CORE_LOG("cpu%d: ERXPFGCTL_EL1 write sel=%d <- 0x%lx",
                          env_cpu(env)->cpu_index, sel, (unsigned long)value);
}

/*
 * ERXPFGCDN_EL1 - Selected Error Record Pseudo-Fault Generation Countdown
 */
static uint64_t erxpfgcdn_el1_read(CPUARMState *env, const ARMCPRegInfo *ri)
{
    ErrorRecordCoreState *cs = get_core_state(env);
    int sel;
    uint64_t val;

    if (!cs) {
        return 0;
    }
    sel = cs->errselr;
    if (sel >= cs->group.count) {
        return 0;
    }
    val = cs->group.records[sel].inj.pfgcdn;
    ERROR_RECORD_CORE_LOG("cpu%d: ERXPFGCDN_EL1 read sel=%d -> 0x%lx",
                          env_cpu(env)->cpu_index, sel, (unsigned long)val);
    return val;
}

static void erxpfgcdn_el1_write(CPUARMState *env, const ARMCPRegInfo *ri,
                                uint64_t value)
{
    ErrorRecordCoreState *cs = get_core_state(env);
    int sel;
    uint64_t pfgctl;

    if (!cs) {
        return;
    }
    sel = cs->errselr;
    if (sel >= cs->group.count) {
        return;
    }
    cs->group.records[sel].inj.pfgcdn = value;
    pfgctl = cs->group.records[sel].inj.pfgctl;
    ERROR_RECORD_CORE_LOG("cpu%d: ERXPFGCDN_EL1 write sel=%d <- 0x%lx (CDNEN=%d)",
                          env_cpu(env)->cpu_index, sel, (unsigned long)value,
                          !!(pfgctl & ERXPFGCTL_CDNEN));

    /*
     * Arm or stop the per-CPU countdown timer.
     *  - CDNEN=0 or value=0: disarm.
     *  - CDNEN=1 and value!=0: schedule expiry. Real hardware uses CPU
     *    cycles; we approximate with nanoseconds for simplicity (1 ns / unit).
     */
    if ((pfgctl & ERXPFGCTL_CDNEN) && value != 0) {
        cs->cdn_active_record = sel;
        timer_mod(cs->cdn_timer,
                  qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL) + (int64_t)value);
    } else {
        timer_del(cs->cdn_timer);
        cs->cdn_active_record = -1;
    }
}

/*
 * ARM RAS system register definitions.
 * Encoding: op0=3, op1=0, CRn=5, CRm=3/4/5, op2=varies
 */
static const ARMCPRegInfo error_record_core_reginfo[] = {
    /* ERRIDR_EL1: op0=3, op1=0, CRn=5, CRm=3, op2=0 */
    { .name = "ERRIDR_EL1", .state = ARM_CP_STATE_AA64,
      .opc0 = 3, .opc1 = 0, .crn = 5, .crm = 3, .opc2 = 0,
      .type = ARM_CP_IO | ARM_CP_NO_RAW | ARM_CP_OVERRIDE,
      .access = PL1_R,
      .readfn = erridr_el1_read,
    },
    /* ERRSELR_EL1: op0=3, op1=0, CRn=5, CRm=3, op2=1 */
    { .name = "ERRSELR_EL1", .state = ARM_CP_STATE_AA64,
      .opc0 = 3, .opc1 = 0, .crn = 5, .crm = 3, .opc2 = 1,
      .type = ARM_CP_IO | ARM_CP_NO_RAW | ARM_CP_OVERRIDE,
      .access = PL1_RW,
      .readfn = errselr_el1_read,
      .writefn = errselr_el1_write,
    },
    /* ERXFR_EL1: op0=3, op1=0, CRn=5, CRm=4, op2=0 */
    { .name = "ERXFR_EL1", .state = ARM_CP_STATE_AA64,
      .opc0 = 3, .opc1 = 0, .crn = 5, .crm = 4, .opc2 = 0,
      .type = ARM_CP_IO | ARM_CP_NO_RAW | ARM_CP_OVERRIDE,
      .access = PL1_R,
      .readfn = erxfr_el1_read,
    },
    /* ERXCTLR_EL1: op0=3, op1=0, CRn=5, CRm=4, op2=1 */
    { .name = "ERXCTLR_EL1", .state = ARM_CP_STATE_AA64,
      .opc0 = 3, .opc1 = 0, .crn = 5, .crm = 4, .opc2 = 1,
      .type = ARM_CP_IO | ARM_CP_NO_RAW | ARM_CP_OVERRIDE,
      .access = PL1_RW,
      .readfn = erxctlr_el1_read,
      .writefn = erxctlr_el1_write,
    },
    /* ERXSTATUS_EL1: op0=3, op1=0, CRn=5, CRm=4, op2=2 */
    { .name = "ERXSTATUS_EL1", .state = ARM_CP_STATE_AA64,
      .opc0 = 3, .opc1 = 0, .crn = 5, .crm = 4, .opc2 = 2,
      .type = ARM_CP_IO | ARM_CP_NO_RAW | ARM_CP_OVERRIDE,
      .access = PL1_RW,
      .readfn = erxstatus_el1_read,
      .writefn = erxstatus_el1_write,
    },
    /* ERXADDR_EL1: op0=3, op1=0, CRn=5, CRm=4, op2=3 */
    { .name = "ERXADDR_EL1", .state = ARM_CP_STATE_AA64,
      .opc0 = 3, .opc1 = 0, .crn = 5, .crm = 4, .opc2 = 3,
      .type = ARM_CP_IO | ARM_CP_NO_RAW | ARM_CP_OVERRIDE,
      .access = PL1_RW,
      .readfn = erxaddr_el1_read,
      .writefn = erxaddr_el1_write,
    },
    /* ERXPFGF_EL1: op0=3, op1=0, CRn=5, CRm=4, op2=4 */
    { .name = "ERXPFGF_EL1", .state = ARM_CP_STATE_AA64,
      .opc0 = 3, .opc1 = 0, .crn = 5, .crm = 4, .opc2 = 4,
      .type = ARM_CP_IO | ARM_CP_NO_RAW | ARM_CP_OVERRIDE,
      .access = PL1_R,
      .readfn = erxpfgf_el1_read,
    },
    /* ERXPFGCTL_EL1: op0=3, op1=0, CRn=5, CRm=4, op2=5 */
    { .name = "ERXPFGCTL_EL1", .state = ARM_CP_STATE_AA64,
      .opc0 = 3, .opc1 = 0, .crn = 5, .crm = 4, .opc2 = 5,
      .type = ARM_CP_IO | ARM_CP_NO_RAW | ARM_CP_OVERRIDE,
      .access = PL1_RW,
      .readfn = erxpfgctl_el1_read,
      .writefn = erxpfgctl_el1_write,
    },
    /* ERXPFGCDN_EL1: op0=3, op1=0, CRn=5, CRm=4, op2=6 */
    { .name = "ERXPFGCDN_EL1", .state = ARM_CP_STATE_AA64,
      .opc0 = 3, .opc1 = 0, .crn = 5, .crm = 4, .opc2 = 6,
      .type = ARM_CP_IO | ARM_CP_NO_RAW | ARM_CP_OVERRIDE,
      .access = PL1_RW,
      .readfn = erxpfgcdn_el1_read,
      .writefn = erxpfgcdn_el1_write,
    },
    /* ERXMISC0_EL1: op0=3, op1=0, CRn=5, CRm=5, op2=0 */
    { .name = "ERXMISC0_EL1", .state = ARM_CP_STATE_AA64,
      .opc0 = 3, .opc1 = 0, .crn = 5, .crm = 5, .opc2 = 0,
      .type = ARM_CP_IO | ARM_CP_NO_RAW | ARM_CP_OVERRIDE,
      .access = PL1_RW,
      .readfn = erxmisc0_el1_read,
      .writefn = erxmisc0_el1_write,
    },
    /* ERXMISC1_EL1: op0=3, op1=0, CRn=5, CRm=5, op2=1 */
    { .name = "ERXMISC1_EL1", .state = ARM_CP_STATE_AA64,
      .opc0 = 3, .opc1 = 0, .crn = 5, .crm = 5, .opc2 = 1,
      .type = ARM_CP_IO | ARM_CP_NO_RAW | ARM_CP_OVERRIDE,
      .access = PL1_RW,
      .readfn = erxmisc1_el1_read,
      .writefn = erxmisc1_el1_write,
    },
};

ErrorRecordCoreGlobalState *error_record_core_get_state(void)
{
    return g_core_ras_state;
}

void error_record_core_connect_irqs(int cpu_idx, qemu_irq fhi_irq,
                                    qemu_irq eri_irq)
{
    ErrorRecordCoreState *cs;

    if (!g_core_ras_state || cpu_idx < 0 ||
        cpu_idx >= g_core_ras_state->num_cpus) {
        return;
    }
    cs = &g_core_ras_state->cpu_state[cpu_idx];
    cs->fhi_irq = fhi_irq;
    cs->eri_irq = eri_irq;
    ERROR_RECORD_CORE_LOG("cpu%d: connected FHI/ERI PPI lines", cpu_idx);
}

void error_record_core_register_cpus(int num_cpus, int records_per_cpu)
{
    int i, j;

    g_core_ras_state = g_new0(ErrorRecordCoreGlobalState, 1);
    g_core_ras_state->num_cpus = num_cpus;
    g_core_ras_state->records_per_cpu = records_per_cpu;

    for (i = 0; i < num_cpus; i++) {
        ErrorRecordCoreState *cs = &g_core_ras_state->cpu_state[i];
        ARMCPU *cpu = ARM_CPU(qemu_get_cpu(i));

        cs->errselr = 0;
        cs->group.count = records_per_cpu;
        cs->group.type = DRAM; /* core type, reusing DRAM gsr logic */
        cs->group.index = i;
        cs->cdn_active_record = -1;
        cs->cdn_timer = timer_new_ns(QEMU_CLOCK_VIRTUAL,
                                     core_ras_cdn_timer_cb, cs);

        /* Initialize Feature Register for each record */
        for (j = 0; j < records_per_cpu; j++) {
            ErrorFr fr;

            /*
             * ERR<n>FR initial value, encoded with named bit-fields so the
             * meaning is obvious:
             *   ED  = 0b10  Error detection / reporting controllable by SW
             *   UI  = 0b10  UE -> ERI controllable
             *   FI  = 0b10  Fault Handling Interrupt controllable
             *   UE  = 0b10  Uncorrected Error reporting supported
             *   CFI = 0b10  Corrected Fault Injection supported
             *   CEC = 0b010 8-bit Corrected Error counter
             *   DUI = 0b10  UEU -> ERI controllable
             *   INJ = 0b10  Error injection (PFG) supported
             *   CI  = 0b10  Critical Interrupt controllable
             */
            fr.value = 0;
            fr.ed  = 0x2;
            fr.ui  = 0x2;
            fr.fi  = 0x2;
            fr.ue  = 0x2;
            fr.cfi = 0x2;
            fr.cec = 0x2;
            fr.dui = 0x2;
            fr.inj = 0x2;
            fr.ci  = 0x2;

            cs->group.records[j].fr.value = fr.value;

            ERROR_RECORD_CORE_LOG("cpu%d: init ERR%d.FR = 0x%lx",
                                  i, j, (unsigned long)fr.value);
        }

        /* Register the system registers for this CPU */
        define_arm_cp_regs(cpu, error_record_core_reginfo);

        ERROR_RECORD_CORE_LOG("Registered on-core RAS regs for cpu%d "
                              "(%d records)", i, records_per_cpu);
    }
}
