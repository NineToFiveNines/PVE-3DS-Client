// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z
#pragma once
#include <stdbool.h>
#include "settings.h"

#define APP_NAME      "PocketVE"
#define APP_VERSION   "0.10.0"
#define APP_DIR       "sdmc:/3ds/PocketVE"
#define SETTINGS_PATH APP_DIR "/settings.json"
#define I18N_DIR      "romfs:/i18n"


extern PvSettings g_cfg;
