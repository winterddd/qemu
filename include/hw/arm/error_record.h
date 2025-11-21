#ifndef ERROR_RECORD_H
#define ERROR_RECORD_H

#include "qemu/osdep.h"
#include "hw/sysbus.h"

#include "error_record_regs.h"

uint64_t error_record_read(ErrorRecordGroup *group, int i, hwaddr addr);
void error_record_write(ErrorRecordGroup *group, int i, hwaddr addr, uint64_t val, qemu_irq irq);
uint64_t error_record_inj_read(ErrorRecordGroup *group, int i, hwaddr addr);
void error_record_inj_write(ErrorRecordGroup *group, int i, hwaddr addr, uint64_t val, qemu_irq irq);
uint64_t error_record_group_read(ErrorRecordGroup *group, hwaddr addr);
void error_record_group_write(qemu_irq irq, ErrorRecordGroup *group, hwaddr addr, uint64_t val);

#endif
