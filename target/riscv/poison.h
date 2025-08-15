/*
 * RISC-V Memory Poison Support for QEMU
 *
 * Copyright (c) 2024
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms and conditions of the GNU General Public License,
 * version 2 or later, as published by the Free Software Foundation.
 *
 * This program is distributed in the hope it will be useful, but WITHOUT
 * ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
 * FITNESS FOR A PARTICULAR PURPOSE.  See the GNU General Public License for
 * more details.
 *
 * You should have received a copy of the GNU General Public License along with
 * this program.  If not, see <http://www.gnu.org/licenses/>.
 */

#ifndef RISCV_POISON_H
#define RISCV_POISON_H

#include "qemu/osdep.h"
#include "qemu/thread.h"
#include "exec/hwaddr.h"

/* Maximum number of poison addresses that can be tracked */
#define RISCV_POISON_MAX_ADDRESSES 32

/* Poison address types */
typedef enum {
    RISCV_POISON_TYPE_READ = 0x1,   /* Triggers on read access */
    RISCV_POISON_TYPE_WRITE = 0x2,  /* Triggers on write access */
    RISCV_POISON_TYPE_EXEC = 0x4,   /* Triggers on execute access */
    RISCV_POISON_TYPE_ALL = 0x7,    /* Triggers on any access */
} RISCVPoisonType;

/* Poison address structure */
typedef struct RISCVPoisonAddress {
    hwaddr addr;            /* Poison address */
    RISCVPoisonType type;   /* Type of access that triggers poison */
    bool enabled;           /* Whether this address is active */
    char name[64];          /* Human-readable name for the address */
} RISCVPoisonAddress;

/* Global poison context structure (shared across all CPU cores) */
typedef struct RISCVPoisonContext {
    RISCVPoisonAddress addresses[RISCV_POISON_MAX_ADDRESSES];
    int num_addresses;      /* Number of active addresses */
    bool enabled;           /* Global poison feature enable/disable */
    QemuMutex lock;         /* Mutex for thread-safe access */
} RISCVPoisonContext;

/* Function declarations */

/**
 * Initialize global poison context (called once at startup)
 */
void riscv_poison_init_global(void);

/**
 * Add a poison address
 * @param addr: Address to poison
 * @param type: Type of access that triggers poison
 * @param name: Human-readable name for the address
 * @return: Address index on success, -1 on failure
 */
int riscv_poison_add_address(hwaddr addr, RISCVPoisonType type, 
                            const char *name);

/**
 * Remove a poison address by index
 * @param index: Index of the address to remove
 * @return: true on success, false on failure
 */
bool riscv_poison_remove_address(int index);

/**
 * Remove a poison address by address value
 * @param addr: Address to remove
 * @return: true on success, false on failure
 */
bool riscv_poison_remove_address_by_addr(hwaddr addr);

/**
 * Clear all poison addresses
 */
void riscv_poison_clear_all(void);

/**
 * Enable or disable poison functionality
 * @param enabled: true to enable, false to disable
 */
void riscv_poison_set_enabled(bool enabled);

/**
 * Check if an address access should trigger poison
 * @param addr: Physical address being accessed
 * @param type: Type of access (read, write, execute)
 * @return: true if poison should trigger, false otherwise
 */
bool riscv_poison_check_access(hwaddr addr, RISCVPoisonType type);

/**
 * Get poison address information
 * @param index: Address index
 * @param poison_addr: Pointer to store address information
 * @return: true on success, false on failure
 */
bool riscv_poison_get_address(int index, RISCVPoisonAddress *poison_addr);

/**
 * Get number of active poison addresses
 * @return: Number of active addresses
 */
int riscv_poison_get_num_addresses(void);

/**
 * Check if poison functionality is enabled
 * @return: true if enabled, false otherwise
 */
bool riscv_poison_is_enabled(void);

#endif /* RISCV_POISON_H */
