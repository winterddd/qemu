#ifndef ERROR_RECORD_DRAM_H
#define ERROR_RECORD_DRAM_H

#include "hw/sysbus.h"
#include "qemu/osdep.h"
#include "hw/qdev-properties.h"

#include "error_record.h"

#define TYPE_ERROR_RECORD_DRAM "ERROR_RECORD_DRAM"
//#define ERROR_RECORD_DRAM(obj) OBJECT_CHECK(ErrorRecordDramState, (obj), TYPE_ERROR_RECORD_DRAM)
OBJECT_DECLARE_SIMPLE_TYPE(ErrorRecordDramState, ERROR_RECORD_DRAM)

#define ERROR_RECORD_DRAM_MMIO_SIZE 0x1000
#define ERROR_RECORD_DRAM_SIGNATURE 0x12345678
#define ERROR_RECORD_DRAM_IRQ_NUM 1

typedef struct ErrorRecordDramState {
    SysBusDevice parent_obj;
    MemoryRegion iomem;
    qemu_irq irq;
    
    ErrorRecordGroup *error_record_group;
    int count;
    int type;
} ErrorRecordDramState;

#endif
