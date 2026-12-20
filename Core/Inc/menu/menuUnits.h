/*
 * menuUnits.h
 *
 * Copyright (C) 2026 tunefish.at
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * This file is part of OpenElixir-02, based on the LXR firmware. It is
 * licensed under the GNU General Public License version 3, with the
 * additional permission and terms in NOTICE.md. See LICENSE and NOTICE.md in
 * the root of the repository.
 *
 * Units on the edit page: a parameter's value in its physical unit (ms, Hz,
 * dB, ...), computed with the sound engine's formulas.
 */
#ifndef MENUUNITS_H_
#define MENUUNITS_H_

#include <stdint.h>

#define MENU_UNITS_LEN	24

/** the value v of parameter par in its unit ("148 ms"), 0 if it has none */
uint8_t menuUnits_text(const uint16_t par, const uint8_t v, char* buf);
/** adds the unit to an edit page value row (16 characters, the number in the last 3), in fixed
 *  columns: "  1 (     1 ms)" */
void menuUnits_appendToRow(const uint16_t par, const uint8_t v, char* row);

#endif /* MENUUNITS_H_ */
