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

#include "qemu/osdep.h"
#include "poison.h"
#include "qemu/log.h"
#include "qemu/thread.h"
#include <string.h>

/* Global poison context (shared across all CPU cores) */
static RISCVPoisonContext *global_poison_ctx = NULL;

void riscv_poison_init_global(void)
{
    if (global_poison_ctx) {
        return; /* Already initialized */
    }
    
    global_poison_ctx = g_malloc0(sizeof(RISCVPoisonContext));
    global_poison_ctx->num_addresses = 0;
    global_poison_ctx->enabled = false;
    
    /* Initialize mutex for thread-safe access */
    qemu_mutex_init(&global_poison_ctx->lock);
    
    /* Clear all addresses */
    memset(global_poison_ctx->addresses, 0, 
           sizeof(global_poison_ctx->addresses));
           
    qemu_log_mask(LOG_TRACE, "RISC-V: Global poison context initialized\n");
}

int riscv_poison_add_address(hwaddr addr, RISCVPoisonType type, 
                            const char *name)
{
    if (!global_poison_ctx) {
        qemu_log_mask(LOG_GUEST_ERROR, 
                     "RISC-V: Global poison context not initialized\n");
        return -1;
    }
    
    qemu_mutex_lock(&global_poison_ctx->lock);
    
    if (global_poison_ctx->num_addresses >= RISCV_POISON_MAX_ADDRESSES) {
        qemu_mutex_unlock(&global_poison_ctx->lock);
        qemu_log_mask(LOG_GUEST_ERROR, 
                     "RISC-V: Maximum poison addresses reached\n");
        return -1;
    }
    
    /* Check if address already exists */
    for (int i = 0; i < RISCV_POISON_MAX_ADDRESSES; i++) {
        RISCVPoisonAddress *poison_addr = &global_poison_ctx->addresses[i];
        if (poison_addr->enabled && poison_addr->addr == addr) {
            qemu_mutex_unlock(&global_poison_ctx->lock);
            qemu_log_mask(LOG_GUEST_ERROR, 
                         "RISC-V: Address 0x%lx already poisoned\n", addr);
            return -1;
        }
    }
    
    /* Find an available slot */
    int index = -1;
    for (int i = 0; i < RISCV_POISON_MAX_ADDRESSES; i++) {
        if (!global_poison_ctx->addresses[i].enabled) {
            index = i;
            break;
        }
    }
    
    if (index == -1) {
        qemu_mutex_unlock(&global_poison_ctx->lock);
        qemu_log_mask(LOG_GUEST_ERROR, 
                     "RISC-V: No available poison address slots\n");
        return -1;
    }
    
    /* Configure the address */
    RISCVPoisonAddress *poison_addr = &global_poison_ctx->addresses[index];
    poison_addr->addr = addr;
    poison_addr->type = type;
    poison_addr->enabled = true;
    
    if (name) {
        strncpy(poison_addr->name, name, sizeof(poison_addr->name) - 1);
        poison_addr->name[sizeof(poison_addr->name) - 1] = '\0';
    } else {
        snprintf(poison_addr->name, sizeof(poison_addr->name), "poison_%d", index);
    }
    
    global_poison_ctx->num_addresses++;
    
    qemu_mutex_unlock(&global_poison_ctx->lock);
    
    qemu_log_mask(LOG_TRACE, 
                 "RISC-V: Added poison address [%d]: 0x%lx, type=%d, name=%s\n",
                 index, addr, type, poison_addr->name);
    
    return index;
}

bool riscv_poison_remove_address(int index)
{
    if (!global_poison_ctx) {
        return false;
    }
    
    qemu_mutex_lock(&global_poison_ctx->lock);
    
    if (index < 0 || index >= RISCV_POISON_MAX_ADDRESSES) {
        qemu_mutex_unlock(&global_poison_ctx->lock);
        return false;
    }
    
    if (!global_poison_ctx->addresses[index].enabled) {
        qemu_mutex_unlock(&global_poison_ctx->lock);
        return false;
    }
    
    /* Clear the address */
    memset(&global_poison_ctx->addresses[index], 0, sizeof(RISCVPoisonAddress));
    global_poison_ctx->num_addresses--;
    
    qemu_mutex_unlock(&global_poison_ctx->lock);
    
    qemu_log_mask(LOG_TRACE, 
                 "RISC-V: Removed poison address [%d]\n", index);
    
    return true;
}

bool riscv_poison_remove_address_by_addr(hwaddr addr)
{
    if (!global_poison_ctx) {
        return false;
    }
    
    qemu_mutex_lock(&global_poison_ctx->lock);
    
    for (int i = 0; i < RISCV_POISON_MAX_ADDRESSES; i++) {
        RISCVPoisonAddress *poison_addr = &global_poison_ctx->addresses[i];
        if (poison_addr->enabled && poison_addr->addr == addr) {
            /* Clear the address */
            memset(poison_addr, 0, sizeof(RISCVPoisonAddress));
            global_poison_ctx->num_addresses--;
            
            qemu_mutex_unlock(&global_poison_ctx->lock);
            
            qemu_log_mask(LOG_TRACE, 
                         "RISC-V: Removed poison address 0x%lx\n", addr);
            return true;
        }
    }
    
    qemu_mutex_unlock(&global_poison_ctx->lock);
    return false;
}

void riscv_poison_clear_all(void)
{
    if (!global_poison_ctx) {
        return;
    }
    
    qemu_mutex_lock(&global_poison_ctx->lock);
    
    memset(global_poison_ctx->addresses, 0, sizeof(global_poison_ctx->addresses));
    global_poison_ctx->num_addresses = 0;
    
    qemu_mutex_unlock(&global_poison_ctx->lock);
    
    qemu_log_mask(LOG_TRACE, "RISC-V: All poison addresses cleared\n");
}

void riscv_poison_set_enabled(bool enabled)
{
    if (!global_poison_ctx) {
        return;
    }
    
    qemu_mutex_lock(&global_poison_ctx->lock);
    global_poison_ctx->enabled = enabled;
    qemu_mutex_unlock(&global_poison_ctx->lock);
    
    qemu_log_mask(LOG_TRACE, 
                 "RISC-V: Poison functionality %s\n", 
                 enabled ? "enabled" : "disabled");
}

bool riscv_poison_check_access(hwaddr addr, RISCVPoisonType type)
{
    if (!global_poison_ctx) {
        return false;
    }
    
    qemu_mutex_lock(&global_poison_ctx->lock);
    
    if (!global_poison_ctx->enabled) {
        qemu_mutex_unlock(&global_poison_ctx->lock);
        return false;
    }
    
    for (int i = 0; i < RISCV_POISON_MAX_ADDRESSES; i++) {
        RISCVPoisonAddress *poison_addr = &global_poison_ctx->addresses[i];
        
        if (!poison_addr->enabled) {
            continue;
        }
        
        /* Check if this is the exact poisoned address */
        if (addr == poison_addr->addr) {
            /* Check if access type matches */
            if (poison_addr->type & type) {
                qemu_mutex_unlock(&global_poison_ctx->lock);
                
                qemu_log_mask(LOG_TRACE, 
                             "RISC-V: Poison triggered at 0x%lx by %s access on address [%d] %s\n",
                             addr, 
                             (type == RISCV_POISON_TYPE_READ) ? "read" :
                             (type == RISCV_POISON_TYPE_WRITE) ? "write" :
                             (type == RISCV_POISON_TYPE_EXEC) ? "exec" : "unknown",
                             i, poison_addr->name);
                return true;
            }
        }
    }
    
    qemu_mutex_unlock(&global_poison_ctx->lock);
    return false;
}

bool riscv_poison_get_address(int index, RISCVPoisonAddress *poison_addr)
{
    if (!global_poison_ctx || !poison_addr) {
        return false;
    }
    
    qemu_mutex_lock(&global_poison_ctx->lock);
    
    if (index < 0 || index >= RISCV_POISON_MAX_ADDRESSES) {
        qemu_mutex_unlock(&global_poison_ctx->lock);
        return false;
    }
    
    if (!global_poison_ctx->addresses[index].enabled) {
        qemu_mutex_unlock(&global_poison_ctx->lock);
        return false;
    }
    
    *poison_addr = global_poison_ctx->addresses[index];
    qemu_mutex_unlock(&global_poison_ctx->lock);
    return true;
}

int riscv_poison_get_num_addresses(void)
{
    if (!global_poison_ctx) {
        return 0;
    }
    
    qemu_mutex_lock(&global_poison_ctx->lock);
    int num = global_poison_ctx->num_addresses;
    qemu_mutex_unlock(&global_poison_ctx->lock);
    
    return num;
}

bool riscv_poison_is_enabled(void)
{
    if (!global_poison_ctx) {
        return false;
    }
    
    qemu_mutex_lock(&global_poison_ctx->lock);
    bool enabled = global_poison_ctx->enabled;
    qemu_mutex_unlock(&global_poison_ctx->lock);
    
    return enabled;
}