// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z









#ifndef PV_CONTROLS_H
#define PV_CONTROLS_H

#include <stdbool.h>
#include <stdint.h>


#define CK_A        (1u << 0)
#define CK_B        (1u << 1)
#define CK_SELECT   (1u << 2)
#define CK_START    (1u << 3)
#define CK_DRIGHT   (1u << 4)
#define CK_DLEFT    (1u << 5)
#define CK_DUP      (1u << 6)
#define CK_DDOWN    (1u << 7)
#define CK_R        (1u << 8)
#define CK_L        (1u << 9)
#define CK_X        (1u << 10)
#define CK_Y        (1u << 11)
#define CK_ZL       (1u << 14)
#define CK_ZR       (1u << 15)
#define CK_TOUCH    (1u << 20)
#define CK_CSTICK   (0xFu << 24)
#define CK_CPAD     (0xFu << 28)

typedef enum {
	CB_A, CB_B, CB_X, CB_Y, CB_L, CB_R, CB_START, CB_SELECT,
	CB_UPDOWN,
	CB_LEFTRIGHT,
	CB_CPAD,
	CB_CSTICK,
	CB_ZLZR,
	CB_TOUCH,
	CB_COUNT
} CtlButton;


typedef enum {
	CR_SELECT, CR_BACK, CR_SECONDARY, CR_SEARCH, CR_TAB, CR_REFRESH, CR_MENU, CR_HELP,
	CR_FOCUS, CR_ADJUST, CR_SCROLL, CR_OTHER
} CtlRole;

#define CTLF_HINT 1u
#define CTLF_NEW  2u

typedef struct {
	CtlButton   btn;
	const char *label;
	unsigned    flags;
} CtlRow;

#define CTL_MAX_ROWS 12

typedef struct CtlMap {
	const char *id;
	const char *help;
	bool        terminal;
	CtlRow      rows[CTL_MAX_ROWS];
} CtlMap;


extern const CtlMap *const CTL_ALL[];


extern const CtlMap CTL_SERVERS, CTL_SERVERS_EMPTY, CTL_SERVERS_BROKEN, CTL_SRV_ADD, CTL_SRV_FORM, CTL_SRV_BUSY,
	CTL_SRV_FINGER, CTL_SRV_CHANGED, CTL_SRV_CONFIRM, CTL_SRV_MSG, CTL_SRV_CORRUPT, CTL_SRV_DELETE,
	CTL_SETTINGS, CTL_ABOUT, CTL_HELP, CTL_MENU, CTL_ONBOARD_LANG, CTL_ONBOARD_REC, CTL_ONBOARD_ADD,
	CTL_DASH_GUESTS, CTL_DASH_NODES, CTL_DASH_STORAGE, CTL_DASH_TASKS, CTL_NODE, CTL_GUEST_SUMMARY,
	CTL_GUEST_CONFIG, CTL_GUEST_SNAPS, CTL_STORAGE, CTL_TASK, CTL_ACT_MENU, CTL_ACT_PICK, CTL_ACT_CONFIRM,
	CTL_ACT_ACTIVITY, CTL_ACT_LOG, CTL_WZ_SOURCE, CTL_WZ_SETTINGS, CTL_WZ_SUMMARY, CTL_PBS_LIST,
	CTL_PBS_STORE, CTL_PBS_CONFIRM, CTL_CFG_FIELD, CTL_CFG_REVIEW, CTL_HW_FORM, CTL_CONSOLE;

CtlRole  ctl_role(CtlButton b);
uint32_t ctl_keys(CtlButton b);
const char *ctl_glyph(CtlButton b);
bool     ctl_has(const CtlMap *m, CtlButton b);
const CtlRow *ctl_row(const CtlMap *m, CtlButton b);


bool     ctl_down(const CtlMap *m, CtlButton b, uint32_t down);

int      ctl_hints(const CtlMap *m, uint32_t hideMask, const CtlRow *out[3]);

#define CTL_BIT(b) (1u << (b))

#endif
