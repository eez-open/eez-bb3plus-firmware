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

#include <eez/gui/gui.h>

#include <bb3/calibration/module_calibration.h>

namespace eez {
namespace calibration {

/// Draws in the canvas how much the measured value differs from the set one over
/// the range of the value: the points and the line through them. The scale follows
/// from the largest difference.
void drawChart(const gui::WidgetCursor &widgetCursor, const ValueInfo &info, const std::vector<Point> &points);

} // namespace calibration
} // namespace eez
