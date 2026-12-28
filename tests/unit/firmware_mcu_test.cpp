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

// Unit tests of the MCU check of the firmware upload (bb3/system_update/firmware_mcu.h).

#include <string.h>

#include <string>

#include "test.h"

#include <bb3/system_update/firmware_mcu.h>

using namespace eez::system_update;

TEST(firmware_mcu_known) {
    const Mcu *mcu = findMcu(0x478);
    CHECK(mcu && strcmp(mcu->name, "STM32H523/533") == 0 && mcu->pageSize == 8192);
    CHECK(findMcu(0x474) && findMcu(0x484) && findMcu(0x421));
    CHECK(!findMcu(0) && !findMcu(0x123));
}

TEST(firmware_mcu_dfu_layout) {
    // the DCP405+ with the STM32H503
    CHECK_EQ((int)getMcuOfDfuLayout("@Internal Flash /0x08000000/16*08Kg"), 0x474);
    CHECK_EQ((int)getMcuOfDfuLayout("@Internal Flash   /0x08000000/32*08Kg"), 0x478);
    CHECK_EQ((int)getMcuOfDfuLayout("@Internal Flash   /0x08000000/64*08Kg"), 0x478);
    CHECK_EQ((int)getMcuOfDfuLayout("@Internal Flash   /0x08000000/256*08Kg"), 0x484);
    // a part for each bank
    CHECK_EQ((int)getMcuOfDfuLayout("@Internal Flash /0x08000000/8*08Kg,8*08Kg"), 0x474);
    CHECK_EQ((int)getMcuOfDfuLayout("@Internal Flash /0x08000000/16*08Kg,16*08Kg"), 0x478);
    // not an STM32H5
    CHECK_EQ((int)getMcuOfDfuLayout("@Internal Flash  /0x08000000/04*016Kg,01*064Kg,03*128Kg"), 0);
    CHECK_EQ((int)getMcuOfDfuLayout("@Internal Flash  /0x08000000/064*02Kg"), 0);
    // not known
    CHECK_EQ((int)getMcuOfDfuLayout("@Internal Flash /0x08000000/3*08Kg"), 0);
    CHECK_EQ((int)getMcuOfDfuLayout("@Internal Flash /0x08000000/"), 0);
    CHECK_EQ((int)getMcuOfDfuLayout("@Internal Flash /0x08000000/16*08"), 0);
    CHECK_EQ((int)getMcuOfDfuLayout("@Option Bytes /0x50022000/01*088 e"), 0);
    CHECK_EQ((int)getMcuOfDfuLayout(""), 0);
}

TEST(firmware_mcu_check) {
    std::string error;
    CHECK(checkMcu(0x474, 0x474, error));
    // the image has no MCU in its description, the bootloader doesn't tell it
    CHECK(checkMcu(0, 0x478, error));
    CHECK(checkMcu(0x478, 0, error));
    CHECK(error.empty());

    CHECK(!checkMcu(0x474, 0x478, error));
    CHECK(error == "The firmware is for STM32H503, the module has STM32H523/533");
    CHECK(!checkMcu(0x478, 0x123, error));
    CHECK(error == "The firmware is for STM32H523/533, the module has the MCU 0x123");
}
