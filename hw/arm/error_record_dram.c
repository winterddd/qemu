#include "qemu/osdep.h"
#include "hw/sysbus.h"
#include "hw/irq.h"
#include "qemu/log.h"
#include "hw/arm/error_record_dram.h"

#define ERROR_RECORD_DRAM_LOG(fmt, ...) \
    qemu_log("%s: " fmt "\n", __func__, ## __VA_ARGS__)

static uint64_t error_record_dram_mmio_read(void *opaque, hwaddr addr, unsigned size)
{
    ErrorRecordDramState *s = ERROR_RECORD_DRAM(opaque);
    int i;

    ERROR_RECORD_DRAM_LOG("Read from addr 0x%"HWADDR_PRIx", size %d", addr, size);

    switch (addr) {
    case 0x11000:
        return 0x000000000006;
    case 0x21000:
        return 0x000100000006;
    case 0x91000:
        return 0x000000000004;
    case 0xA1000:
        return 0x000100000004;
    case 0x3000 ... 0x30ff:
        i = (addr - 0x3000) / 0x80;
        addr = (addr - 0x3000) % 0x80 / 0x8;
        return s->error_record_group[i].gsr[addr];
    case 0x14000 ... 0x15000:
    case 0x24000 ... 0x25000:
    case 0x94000 ... 0x95000:
    case 0xA4000 ... 0xA5000:
        i = addr / 0x80000;
        addr = (addr % 0x10000) - 0x4100;
        return error_record_group_read(&s->error_record_group[i], addr);
    }

    i = addr / ERROR_RECORD_DRAM_MMIO_SIZE;
    addr %= ERROR_RECORD_DRAM_MMIO_SIZE;

    return error_record_group_read(&s->error_record_group[i], addr);
}

static void error_record_dram_mmio_write(void *opaque, hwaddr addr, 
                               uint64_t val, unsigned size)
{
    ErrorRecordDramState *s = ERROR_RECORD_DRAM(opaque);
    int i;


    if (addr > 0x10000)
        i = addr / 0x80000;
    else
        i = addr / ERROR_RECORD_DRAM_MMIO_SIZE;
    addr %= ERROR_RECORD_DRAM_MMIO_SIZE;

    ERROR_RECORD_DRAM_LOG("Write to addr 0x%"HWADDR_PRIx", value 0x%"PRIx64", size %d, i %d", 
                 addr, val, size, i);
    return error_record_group_write(s->irq, &s->error_record_group[i], addr, val);
}

static const MemoryRegionOps error_record_dram_mmio_ops = {
    .read = error_record_dram_mmio_read,
    .write = error_record_dram_mmio_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = {
        .min_access_size = 8,
        .max_access_size = 8,
    },
    .impl = {
        .min_access_size = 8,
        .max_access_size = 8,
    },
};

static void error_record_dram_init(Object *obj)
{
    ErrorRecordDramState *s = ERROR_RECORD_DRAM(obj);

    memory_region_init_io(&s->iomem, obj, &error_record_dram_mmio_ops, s,
                         "error-record-dram", 0x100000);
    sysbus_init_mmio(SYS_BUS_DEVICE(obj), &s->iomem);
    sysbus_init_irq(SYS_BUS_DEVICE(obj), &s->irq);
    
}

static void error_record_dram_realize(DeviceState *dev, Error **errp)
{
    ErrorRecordDramState *s = ERROR_RECORD_DRAM(dev);

    if (s->type == DRAM) {
        ERROR_RECORD_DRAM_LOG("Realizing device dram");

        s->count = 4;
        s->error_record_group = g_new0(ErrorRecordGroup, s->count);
        for (int i = 0; i < s->count; i++) {
            ErrorRecordGroup *group = &s->error_record_group[i];

            group->type = DRAM;
            group->count = 4;
            group->index = i;
            group->size = ERROR_RECORD_DRAM_MMIO_SIZE;
            for (int j = 0; j < group->count; j++)
                group->records[j].fr.value = 0x40000080044081;

        }
    }

    if (s->type == CMN) {
        ERROR_RECORD_DRAM_LOG("Realizing device cmn");
        s->count = 2;
        s->error_record_group = g_new0(ErrorRecordGroup, s->count);
        for (int i = 0; i < s->count; i++) {
            ErrorRecordGroup *group = &s->error_record_group[i];

            group->type = CMN;
            group->count = 2;
            group->index = i;
            group->size = ERROR_RECORD_DRAM_MMIO_SIZE * 2;
            for (int j = 0; j < group->count; j++)
                group->records[j].fr.value = 0x48A5;

        }
    }
    
    ERROR_RECORD_DRAM_LOG("Device realized successfully");
}

static void error_record_dram_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);

    dc->realize = error_record_dram_realize;
}

static const TypeInfo error_record_dram_info = {
    .name          = TYPE_ERROR_RECORD_DRAM,
    .parent        = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(ErrorRecordDramState),
    .instance_init = error_record_dram_init,
    .class_init    = error_record_dram_class_init,
};

static void error_record_dram_register_types(void)
{
    type_register_static(&error_record_dram_info);
}

type_init(error_record_dram_register_types)
