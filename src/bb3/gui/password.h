/*
 * EEZ BB3+ Application
 * Copyright (C) 2026-present, Envox d.o.o.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */
 
#pragma once

#include <bb3/persist_conf.h>

namespace eez {
namespace gui {

// Asks for the password and calls ok if it is right, calls ok at once if
// there is no password.
void checkPassword(const char *label, persist_conf::PasswordType passwordType, void (*ok)());

void editSystemPassword();
void editCalibrationPassword();

}
} // namespace gui
