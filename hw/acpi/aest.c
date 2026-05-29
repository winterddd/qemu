/*
 * Support for generating APEI tables and recording CPER for Guests
 *
 * Copyright (c) 2020 HUAWEI TECHNOLOGIES CO., LTD.
 *
 * Author: Dongjiu Geng <gengdongjiu@huawei.com>
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.

 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.

 * You should have received a copy of the GNU General Public License along
 * with this program; if not, see <http://www.gnu.org/licenses/>.
 */

#include "qemu/osdep.h"
#include "qemu/units.h"
#include "hw/acpi/aest.h"
#include "hw/acpi/aml-build.h"
#include "qemu/error-report.h"
#include "hw/acpi/generic_event_device.h"
#include "hw/nvram/fw_cfg.h"
#include "qemu/uuid.h"
#include "hw/arm/error_record_dram.h"

#define AEST_ERROR_FW_CFG_FILE           "etc/aest"

static void build_aest_processor_spec(GArray *table_data)
{
    /* Processor ID */
    build_append_int_noprefix(table_data, 0, 4);
    /* Resource Type */
    build_append_int_noprefix(table_data, 0, 1);
    /* Reserved */
    build_append_int_noprefix(table_data, 0, 1);
    /* Flags (decoded Below) */
    build_append_int_noprefix(table_data, 0, 1);
    /* Revision */
    build_append_int_noprefix(table_data, 0, 1);
    /* Processor Affinity Structure */
    build_append_int_noprefix(table_data, 0, 8);
    /* Cache Reference */
    build_append_int_noprefix(table_data, 0, 4);
    /* Reserved */
    build_append_int_noprefix(table_data, 0, 4);
}

static void build_aest_processor_interface(GArray *table_data)
{
    /* Interface Type */
    build_append_int_noprefix(table_data, 0, 1);
    /* Group Format */
    build_append_int_noprefix(table_data, 0, 1);
    /* Reserved */
    build_append_int_noprefix(table_data, 0, 2);
    /* Flags (decoded below) */
    build_append_int_noprefix(table_data, 0, 4);
    /* Address */
    build_append_int_noprefix(table_data, 0, 8);
    /* Error Record Index */
    build_append_int_noprefix(table_data, 0, 4);
    /* Error Record Count */
    build_append_int_noprefix(table_data, 2, 4);
    /* Error Record Implemented */
    build_append_int_noprefix(table_data, 1, 8);
    /* Error Status Reporting */
    build_append_int_noprefix(table_data, 0, 8);
    /* Addressing Mode */
    build_append_int_noprefix(table_data, 0, 8);
    /* Arm Error Node Device */
    build_append_int_noprefix(table_data, 0, 4);
    /* Processor Affinity */
    build_append_int_noprefix(table_data, 0, 4);
    /* Err-Group Register Addr */
    build_append_int_noprefix(table_data, 0, 8);
    /* Err-Inject Register Addr */
    build_append_int_noprefix(table_data, 0, 8);
    /* IRQ-Config Register Addr */
    build_append_int_noprefix(table_data, 0, 8);
}

static void build_aest_interrupt(GArray *table_data, uint64_t gsiv)
{

    /* Interrupt Type */
    build_append_int_noprefix(table_data, 0, 1);
    /* Reserved */
    build_append_int_noprefix(table_data, 0, 2);
    /* Flags (decoded below) */
    build_append_int_noprefix(table_data, 0, 1);
    /* Gsiv */
    build_append_int_noprefix(table_data, gsiv, 4);
    /* Reserved */
    build_append_int_noprefix(table_data, 0, 4);
}
/* Build Generic Hardware Error Source version 2 (GHESv2) */
static void build_aest_processor_node(GArray *table_data)
{
    //uint64_t node_offset, spec_offset, interface_offset, interrupt_offset;
    
    //node_offset = table_data->len;
    return;
    /* Subtable Type */
    build_append_int_noprefix(table_data, 0, 1);
    /* Length */
    build_append_int_noprefix(table_data, 0xAC, 2);
    /* Reserved */
    build_append_int_noprefix(table_data, 0, 1);
    /* Node Specific Offset */
    build_append_int_noprefix(table_data, 0x2C, 4);
    /* Node Interface Offset */
    build_append_int_noprefix(table_data, 0x44, 4);
    /* Node Interrupt Array Offset */
    build_append_int_noprefix(table_data, 0x94, 4);
    /* Node Interrupt Array Count */
    build_append_int_noprefix(table_data, 2, 4);
    /* Timestamp Rate */
    build_append_int_noprefix(table_data, 0, 8);
    /* Reserved */
    build_append_int_noprefix(table_data, 0, 8);
    /* Error Injection Rate */
    build_append_int_noprefix(table_data, 0, 8);

    //spec_offset = table_data->len - node_offset;
    build_aest_processor_spec(table_data);

    //interface_offset = table_data->len - node_offset;
    build_aest_processor_interface(table_data);

    //interrupt_offset = table_data->len - node_offset;
    build_aest_interrupt(table_data, 0x11);
    build_aest_interrupt(table_data, 0x12);
}

static void build_aest_mem_spec(GArray *table_data)
{
    /* Srat Proximity Domain */
    build_append_int_noprefix(table_data, 0, 4);
}

static void build_aest_mem_interface(GArray *table_data, hwaddr base)
{
    /* Interface Type */
    build_append_int_noprefix(table_data, 1, 1);
    /* Group Format */
    build_append_int_noprefix(table_data, 0, 1);
    /* Reserved */
    build_append_int_noprefix(table_data, 0, 2);
    /* Flags (decoded below) */
    build_append_int_noprefix(table_data, 0x22, 4);
    /* Address */
    build_append_int_noprefix(table_data, base, 8);
    /* Error Record Index */
    build_append_int_noprefix(table_data, 0, 4);
    /* Error Record Count */
    build_append_int_noprefix(table_data, 4, 4);
    /* Error Record Implemented */
    build_append_int_noprefix(table_data, 0xFFFFFFFFFFFFF0, 8);
    /* Error Status Reporting */
    build_append_int_noprefix(table_data, 0, 8);
    /* Addressing Mode */
    build_append_int_noprefix(table_data, 0, 8);
    /* Arm Error Node Device */
    build_append_int_noprefix(table_data, 0, 4);
    /* Processor Affinity */
    build_append_int_noprefix(table_data, 0, 4);
    /* Err-Group Register Addr */
    build_append_int_noprefix(table_data, base + 0xE00, 8);
    /* Err-Inject Register Addr */
    build_append_int_noprefix(table_data, base + 0x800, 8);
    /* IRQ-Config Register Addr */
    build_append_int_noprefix(table_data, 0, 8);
}

/* Build Generic Hardware Error Source version 2 (GHESv2) */
static void build_aest_mem_node(GArray *table_data, hwaddr base)
{
    //uint64_t node_offset, spec_offset, interface_offset, interrupt_offset;
    
    //node_offset = table_data->len;

    /* Subtable Type */
    build_append_int_noprefix(table_data, 1, 1);
    /* Length */
    build_append_int_noprefix(table_data, 0x8C, 2);
    /* Reserved */
    build_append_int_noprefix(table_data, 0, 1);
    /* Node Specific Offset */
    build_append_int_noprefix(table_data, 0x2C, 4);
    /* Node Interface Offset */
    build_append_int_noprefix(table_data, 0x30, 4);
    /* Node Interrupt Array Offset */
    build_append_int_noprefix(table_data, 0x80, 4);
    /* Node Interrupt Array Count */
    build_append_int_noprefix(table_data, 1, 4);
    /* Timestamp Rate */
    build_append_int_noprefix(table_data, 0, 8);
    /* Reserved */
    build_append_int_noprefix(table_data, 0, 8);
    /* Error Injection Rate */
    build_append_int_noprefix(table_data, 0, 8);

    //spec_offset = table_data->len - node_offset;
    build_aest_mem_spec(table_data);

    //interface_offset = table_data->len - node_offset;
    build_aest_mem_interface(table_data, base);

    //interrupt_offset = table_data->len - node_offset;
    build_aest_interrupt(table_data, 0x2C);
}

static void build_aest_cmn_spec(GArray *table_data, hwaddr node_base, hwaddr errgsr)
{
    /* ACPI HID */
    build_append_int_noprefix(table_data, 0x31303743484D5241ULL, 8);
    /* ACPI UID */
    build_append_int_noprefix(table_data, 0, 4);

    /* Vendor Specific Data */
    build_append_int_noprefix(table_data, errgsr, 8);
    build_append_int_noprefix(table_data, node_base, 8);
}

static void build_aest_cmn_interface(GArray *table_data, hwaddr base)
{
    /* Interface Type */
    build_append_int_noprefix(table_data, 2, 1);
    /* Group Format */
    build_append_int_noprefix(table_data, 0, 1);
    /* Reserved */
    build_append_int_noprefix(table_data, 0, 2);
    /* Flags (decoded below) */
    build_append_int_noprefix(table_data, 0x32, 4);
    /* Address */
    build_append_int_noprefix(table_data, base, 8);
    /* Error Record Index */
    build_append_int_noprefix(table_data, 0, 4);
    /* Error Record Count */    
    build_append_int_noprefix(table_data, 1, 4);
    /* Error Record Implemented */
    build_append_int_noprefix(table_data, 1, 8);
    /* Error Status Reporting */
    build_append_int_noprefix(table_data, 0, 8);
    /* Addressing Mode */
    build_append_int_noprefix(table_data, 0, 8);
    /* Arm Error Node Device */
    build_append_int_noprefix(table_data, 0, 4);
    /* Processor Affinity */
    build_append_int_noprefix(table_data, 0, 4);
    /* Err-Group Register Addr */
    build_append_int_noprefix(table_data, base + 0xE00, 8);
    /* Err-Inject Register Addr */
    build_append_int_noprefix(table_data, base + 0x800, 8);
    /* IRQ-Config Register Addr */
    build_append_int_noprefix(table_data, 0, 8);
}

/* Build Generic Hardware Error Source version 2 (GHESv2) */
static void build_aest_cmn_node(GArray *table_data, hwaddr base, hwaddr errgsr)
{
    //uint64_t node_offset, spec_offset, interface_offset, interrupt_offset;
    
    //node_offset = table_data->len;

    /* Subtable Type */
    build_append_int_noprefix(table_data, 3, 1);
    /* Length */
    build_append_int_noprefix(table_data, 0xA4, 2);
    /* Reserved */
    build_append_int_noprefix(table_data, 0, 1);
    /* Node Specific Offset */
    build_append_int_noprefix(table_data, 0x2C, 4);
    /* Node Interface Offset */
    build_append_int_noprefix(table_data, 0x48, 4);
    /* Node Interrupt Array Offset */
    build_append_int_noprefix(table_data, 0x98, 4);
    /* Node Interrupt Array Count */
    build_append_int_noprefix(table_data, 1, 4);
    /* Timestamp Rate */
    build_append_int_noprefix(table_data, 0, 8);
    /* Reserved */
    build_append_int_noprefix(table_data, 0, 8);
    /* Error Injection Rate */
    build_append_int_noprefix(table_data, 0, 8);

    //spec_offset = table_data->len - node_offset;
    build_aest_cmn_spec(table_data, (base & 0xF0000) + 0x1000, errgsr);

    //interface_offset = table_data->len - node_offset;
    build_aest_cmn_interface(table_data, base + 0x4100);

    //interrupt_offset = table_data->len - node_offset;
    build_aest_interrupt(table_data, 0x2D);
}

static void build_aest_cmn_node_group(GArray *table_data, hwaddr base, hwaddr errgsr)
{
    for (int i = 0; i < 2; i++)
        build_aest_cmn_node(table_data, base + (i + 1) * 0x10000, errgsr);
}
/* Build Hardware Error Source Table */
void acpi_build_aest(GArray *table_data,
                     GArray *hardware_errors,
                     BIOSLinker *linker,
                     const char *oem_id, const char *oem_table_id)
{
    AcpiTable table = { .sig = "AEST", .rev = 2,
                        .oem_id = oem_id, .oem_table_id = oem_table_id };

    acpi_table_begin(&table, table_data);

    build_aest_processor_node(table_data);

    for (int i = 0; i < 4; i++)
        build_aest_mem_node(table_data, 0x090d0000 + i * ERROR_RECORD_DRAM_MMIO_SIZE);

    for (int i = 0; i < 2; i++)
        build_aest_cmn_node_group(table_data, 0x09200000 + i * 0x80000, 0);

    acpi_table_end(linker, &table);
}

void acpi_aest_add_fw_cfg(FWCfgState *s,
                          GArray *aest)
{
    /* Create a read-only fw_cfg file for GHES */
    fw_cfg_add_file(s, AEST_ERROR_FW_CFG_FILE, aest->data,
                    aest->len);
}
