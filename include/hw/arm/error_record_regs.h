#ifndef __ERROR_RECORD_REGS_H
#define __ERROR_RECORD_REGS_H

#define MAX_ERROR_RECORDS 32

/* ERR<n>STATUS */
#define ERR_STATUS_AV           BIT(31)
#define ERR_STATUS_V            BIT(30)
#define ERR_STATUS_UE           BIT(29)
#define ERR_STATUS_ER           BIT(28)
#define ERR_STATUS_OF           BIT(27)
#define ERR_STATUS_MV           BIT(26)
#define ERR_STATUS_CE           (BIT(25) | BIT(24))
#define ERR_STATUS_DE           BIT(23)
#define ERR_STATUS_PN           BIT(22)
#define ERR_STATUS_UET          (BIT(21) | BIT(20))
#define ERR_STATUS_CI           BIT(19)
#define ERR_STATUS_IERR         GENMASK_ULL(15, 8)
#define ERR_STATUS_SERR         GENMASK_ULL(7, 0)

/* Theses bits are       write-one-to-clear */
#define ERR_STATUS_W1TC         (ERR_STATUS_AV | ERR_STATUS_V | ERR_STATUS_UE | \
                                ERR_STATUS_ER | ERR_STATUS_OF | ERR_STATUS_MV | \
                                ERR_STATUS_CE | ERR_STATUS_DE | ERR_STATUS_PN | \
                                ERR_STATUS_UET | ERR_STATUS_CI)

#define DRAM 0
#define CMN  1

typedef union ErrorFr {
    struct __attribute__((__packed__)) {
        uint16_t ed:2;
        uint16_t imp:2;
        uint16_t ui:2;
        uint16_t fi:2;
        uint16_t ue:2;
        uint16_t cfi:2;
        uint16_t cec:3;
        uint16_t rp:1;
        uint16_t dui:2;
        uint16_t ceo:2;
        uint16_t inj:2;
        uint16_t ci:2;
        uint16_t ts:2;
    };
    uint64_t value;
} ErrorFr;

typedef union ErrorStatus {
    struct __attribute__((__packed__)) {
        uint16_t serr:8;
        uint16_t ierr:8;
        uint16_t res0:3;
        uint16_t ci:1;
        uint16_t uet:2;
        uint16_t pn:1;
        uint16_t de:1;
        uint16_t ce:2;
        uint16_t mv:1;
        uint16_t of:1;
        uint16_t er:1;
        uint16_t ue:1;
        uint16_t v:1;
        uint16_t av:1;
    };
    uint64_t value;
} ErrorStatus;

#define RERI_CTRL_MASK 0xFFFF000001FDull

typedef union ErrorControl {
    struct __attribute__((__packed__)) {
        uint16_t ed:1;
        uint16_t imp:1;
        uint16_t ui:1;
        uint16_t fi:1;
        uint16_t ue:1;
        uint16_t wui:1;
        uint16_t wfi:1;
        uint16_t wue:1;
        uint16_t cfi:1;
        uint16_t wcfi:1;

        uint16_t dui:1;
        uint16_t wdui:1;
        uint16_t zero:1;
        uint16_t ci:1;
   };
   uint64_t value;
} ErrorControl;

typedef struct __attribute__((__packed__)) ErrorRecordInj {
    uint64_t pfgf;
    uint64_t pfgctl;
    uint64_t pfgcdn;
} ErrorRecordInj;

typedef struct __attribute__((__packed__)) ErrorRecord {
    ErrorFr fr;
    ErrorControl control;
    ErrorStatus status;
    uint64_t addr;
    uint64_t misc[4];
    ErrorRecordInj inj;
} ErrorRecord;


typedef struct __attribute__((__packed__)) ErrorRecordGroup {
    ErrorRecord records[MAX_ERROR_RECORDS];
    uint64_t gsr[8];
    uint32_t devarch;
    int count;
    int type;
    int index;
    uint64_t size;
} ErrorRecordGroup;

#endif
