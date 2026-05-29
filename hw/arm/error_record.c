#include "hw/arm/error_record.h"
#include "hw/irq.h"
#include "qemu/log.h"

#define ERROR_RECORD_LOG(fmt, ...) \
    qemu_log("%s: " fmt "\n", __func__, ## __VA_ARGS__)

uint64_t error_record_read(ErrorRecordGroup *group, int i, hwaddr addr)
{
	ERROR_RECORD_LOG("error_record_read addr: %lx", addr);
	ErrorRecord *record = &group->records[i];

	return *(((uint64_t *)record) + (addr / 8));
}

void error_record_write(ErrorRecordGroup *group, int i, hwaddr addr, uint64_t val, qemu_irq irq)
{
	ErrorRecord *record = &group->records[i];

	if (addr == 0x10) {
		record->status.value &= (~val);
		if (!record->status.v) {
			if (group->type == DRAM)
				group->gsr[i/64] &= (~BIT(i));
			if (group->type == CMN)
				group->gsr[i/32] &= (~BIT(i * 2));
			qemu_set_irq(irq, 0);
		}
	} else
		*(((uint64_t *)record) + (addr >> 3)) = val;
	ERROR_RECORD_LOG("dram: %lx cmn : %lx", group->gsr[i/64], group->gsr[i/32]);
}

uint64_t error_record_inj_read(ErrorRecordGroup *group, int i, hwaddr addr)
{
	ErrorRecord *record = &group->records[i];

	return *(((uint64_t *)record) + (addr >> 3));
}

void error_record_inj_write(ErrorRecordGroup *group, int i, hwaddr addr, uint64_t val, qemu_irq irq)
{
	ErrorRecord *record = &group->records[i];
	ErrorRecordInj *inj = &record->inj;
	int j = group->index;

	*(((uint64_t *)inj) + (addr >> 3)) = val;

	ERROR_RECORD_LOG("error_record_inj_write addr: %lx i %d j %d record ctr %lx", addr, i, j, record->control.value);

	if (addr == 0x8) {
		record->status.value = val;
		if (group->type == DRAM)
			group->gsr[i/64] |= 1 << i;
		if (group->type == CMN)
			group->gsr[i/32] |= 1 << (2 * i);
		if (record->status.av)
			record->addr = 0x8400000043344521;
		ERROR_RECORD_LOG("IRQ handler = %p\n", irq->handler);
		
		if ((record->control.fi))
			qemu_set_irq(irq, 1);
	}
}

uint64_t error_record_group_read(ErrorRecordGroup *group, hwaddr addr)
{
	uint64_t val;
	int i;

	ERROR_RECORD_LOG("error_record_group_read addr: %lx", addr);

	switch(addr) {
	case 0x0 ... 0x7ff:
		i = (addr & 0x7FF) / 0x40;
		val = error_record_read(group, i, (addr & 0x7FF) - i * 0x40);
		break;
	case 0x800 ... 0xDFF:
		i = (addr - 0x800) / 0x40;
		val = error_record_inj_read(group, i, (addr - 0x800) - i * 0x40);
		break;
	case 0xE00 ... 0xEFF:
		i = (addr - 0xE00) / 0x40;
		val = group->gsr[i/64];
		break;
	case 0xFBC:
		val = group->devarch;
		break;
	default:
		val = 0x22222222222;
	}
	return val;
}

void error_record_group_write(qemu_irq irq, ErrorRecordGroup *group, hwaddr addr, uint64_t val) 
{
	int i = 0;

	switch(addr) {
	case 0x0 ... 0x7ff:
		i = (addr & 0x7FF) / 0x40;
		error_record_write(group, i, (addr & 0x7FF) - i * 0x40, val, irq);
		break;
	case 0x800 ... 0xE00:
		i = (addr - 0x800) / 0x40;
		error_record_inj_write(group, i, (addr - 0x800) - i * 0x40, val, irq);
		break;
	default: ;
	}
}
