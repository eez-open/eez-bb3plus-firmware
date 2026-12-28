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

#include <eez/conf-internal.h>

#include <math.h>

#include <initializer_list>

#include <eez/gui/gui.h>
#include <eez/gui/draw.h>

#include <bb3/hmi.h>
#include <bb3/power_channels.h>
#include <bb3/coupling/coupling_picture.h>
#include <bb3/labels-and-colors/labels-and-colors.h>
#include <bb3/gui/document.h>

using namespace eez::gui;

namespace eez {
namespace coupling {

namespace {

// the slots with outputs that the relays connect, from left to right
const int SLOTS[] = { 0, 1, 3 };
const int NUM_CARDS = sizeof(SLOTS) / sizeof(SLOTS[0]);
enum Card { SLOT_1, SLOT_2, SLOT_4 };

// A card is a module. The y coordinates are from the top of the picture, the
// coordinates are the edges between two pixels.
const int CARD_WIDTH = 132;
const int CARD_GAP = 32;
const int CARD_TOP = 12;
const int CARD_BOTTOM = 172;
const int CARD_RADIUS = 8;

const int PICTURE_WIDTH = NUM_CARDS * CARD_WIDTH + (NUM_CARDS - 1) * CARD_GAP;
const int PICTURE_HEIGHT = CARD_BOTTOM + CARD_TOP;

const int BADGE_SIZE = 24;
const int BADGE_MARGIN = 8;

// in a card: the power stage at the left, the terminals at the right, the
// positive one above the negative one as on the front panel of the module
const int STAGE_X = 34;
const int STAGE_RADIUS = 16;
const int TERMINAL_X = 100;
const int TERMINAL_RADIUS = 13;
const int POSITIVE_Y = 72;
const int NEGATIVE_Y = 140;
const int MIDDLE_Y = (POSITIVE_Y + NEGATIVE_Y) / 2;

// the label of a terminal: at its left, on the inner side of its wire
const int LABEL_RIGHT_X = TERMINAL_X - TERMINAL_RADIUS - 2;
const int LABEL_HEIGHT = 20;
const int LABEL_DISTANCE = 4;
// moves a label away from a junction
const int LABEL_JUNCTION_OFFSET = 4;

// the wires around the card of slot 2
const int ABOVE_CARDS_Y = 5;
const int BELOW_CARDS_Y = PICTURE_HEIGHT - 5;

const float WIRE_WIDTH = 2;
const float COUPLING_WIRE_WIDTH = 4;
const int WIRE_RADIUS = 8;
const int JUNCTION_RADIUS = 5;
const float QUARTER_TURN = 1.5707963f;

const uint16_t WIRE_COLOR = COLOR_ID_FG_MUTED;
const uint16_t COUPLING_COLOR = COLOR_ID_FOCUS;
const uint16_t LABEL_COLOR = COLOR_ID_FG;
const uint16_t DISABLED_COLOR = COLOR_ID_FG_DISABLED;

struct Point {
    int x;
    int y;
};

int sign(int value) {
    return value > 0 ? 1 : value < 0 ? -1 : 0;
}

bool hasOutput(Card card) {
    return power_channels::getFirstPowerChannelIndex(SLOTS[card]) >= 0;
}

class Picture {
public:
    Picture(const WidgetCursor &widgetCursor)
        : left(widgetCursor.x + (widgetCursor.w - PICTURE_WIDTH) / 2)
        , top(widgetCursor.y + (widgetCursor.h - PICTURE_HEIGHT) / 2) {
    }

    void draw(Type type) {
        for (int i = 0; i < NUM_CARDS; i++) {
            const Card card = (Card)i;
            // the picture of a coupling is complete without its modules too
            hasStage[card] = hasOutput(card) || isSlotNeeded(type, SLOTS[card]);
            drawCard(card);
        }

        switch (type) {
        case TYPE_COMMON_GROUND: drawCommonGround(); break;
        case TYPE_SPLIT_RAILS: drawSplitRails(); break;
        case TYPE_PARALLEL: drawParallel(); break;
        case TYPE_PARALLEL_1_3: drawParallel14(); break;
        case TYPE_SERIES: drawSeries(); break;
        default:
            for (int i = 0; i < NUM_CARDS; i++) {
                drawOwnOutput((Card)i);
            }
            break;
        }
    }

private:
    const int left;
    const int top;
    bool hasStage[NUM_CARDS];

    static int cardX(Card card) {
        return card * (CARD_WIDTH + CARD_GAP);
    }

    static int stageX(Card card) {
        return cardX(card) + STAGE_X;
    }

    static int terminalX(Card card) {
        return cardX(card) + TERMINAL_X;
    }

    // the middle of the gap at the right of the card
    static int gapX(Card card) {
        return cardX(card) + CARD_WIDTH + CARD_GAP / 2;
    }

    ////////////////////////////////////////////////////////////////////////////
    // The couplings

    void drawCommonGround() {
        drawOwnOutput(SLOT_1);
        drawOwnOutput(SLOT_2);
        drawOwnOutput(SLOT_4);

        drawNegativeConnection(SLOT_1, SLOT_2);
        if (hasOutput(SLOT_4)) {
            drawNegativeConnection(SLOT_2, SLOT_4);
        }
    }

    void drawNegativeConnection(Card from, Card to) {
        drawCouplingWire({
            { terminalX(from) + TERMINAL_RADIUS, NEGATIVE_Y },
            { terminalX(to) - TERMINAL_RADIUS, NEGATIVE_Y }
        });
        drawJunction(stageX(to), NEGATIVE_Y);
    }

    void drawSplitRails() {
        drawOwnOutput(SLOT_1);
        drawOwnOutput(SLOT_2);
        drawOwnOutput(SLOT_4);

        drawCouplingWire({
            { terminalX(SLOT_1) + TERMINAL_RADIUS, NEGATIVE_Y },
            { gapX(SLOT_1), NEGATIVE_Y },
            { gapX(SLOT_1), POSITIVE_Y },
            { terminalX(SLOT_2) - TERMINAL_RADIUS, POSITIVE_Y }
        });
        drawJunction(stageX(SLOT_2), POSITIVE_Y);

        // the three outputs of the supply, the common one is on two terminals
        drawTerminalLabel(SLOT_1, POSITIVE_Y, "V+", LABEL_COLOR);
        drawTerminalLabel(SLOT_1, NEGATIVE_Y, "COM", COUPLING_COLOR);
        drawTerminalLabel(SLOT_2, POSITIVE_Y, "COM", COUPLING_COLOR, LABEL_JUNCTION_OFFSET);
        drawTerminalLabel(SLOT_2, NEGATIVE_Y, "V-", LABEL_COLOR);
    }

    void drawParallel() {
        drawOwnOutput(SLOT_1);
        drawOwnOutput(SLOT_4);

        drawCouplingWire({
            { stageX(SLOT_2), MIDDLE_Y - STAGE_RADIUS },
            { stageX(SLOT_2), POSITIVE_Y },
            { terminalX(SLOT_1) + TERMINAL_RADIUS, POSITIVE_Y }
        });
        drawCouplingWire({
            { stageX(SLOT_2), MIDDLE_Y + STAGE_RADIUS },
            { stageX(SLOT_2), NEGATIVE_Y },
            { terminalX(SLOT_1) + TERMINAL_RADIUS, NEGATIVE_Y }
        });
        drawUnusedTerminals(SLOT_2);
    }

    void drawParallel14() {
        drawOwnOutput(SLOT_1);
        drawOwnOutput(SLOT_2);

        drawCouplingWire({
            { stageX(SLOT_4), MIDDLE_Y - STAGE_RADIUS },
            { stageX(SLOT_4), POSITIVE_Y },
            { gapX(SLOT_2), POSITIVE_Y },
            { gapX(SLOT_2), ABOVE_CARDS_Y },
            { gapX(SLOT_1), ABOVE_CARDS_Y },
            { gapX(SLOT_1), POSITIVE_Y },
            { terminalX(SLOT_1) + TERMINAL_RADIUS, POSITIVE_Y }
        });
        drawCouplingWire({
            { stageX(SLOT_4), MIDDLE_Y + STAGE_RADIUS },
            { stageX(SLOT_4), NEGATIVE_Y },
            { gapX(SLOT_2), NEGATIVE_Y },
            { gapX(SLOT_2), BELOW_CARDS_Y },
            { gapX(SLOT_1), BELOW_CARDS_Y },
            { gapX(SLOT_1), NEGATIVE_Y },
            { terminalX(SLOT_1) + TERMINAL_RADIUS, NEGATIVE_Y }
        });
        drawUnusedTerminals(SLOT_4);
    }

    // The positive side of slot 1 goes to the negative side of slot 2, the
    // terminals of slot 1 have the negative side of slot 1 and the positive side
    // of slot 2.
    void drawSeries() {
        drawStageWire(SLOT_1, NEGATIVE_Y);
        drawTerminals(SLOT_1);
        drawOwnOutput(SLOT_4);

        // the negative terminal of slot 2 stays connected
        drawWire({
            { stageX(SLOT_2), NEGATIVE_Y },
            { terminalX(SLOT_2) - TERMINAL_RADIUS, NEGATIVE_Y }
        }, DISABLED_COLOR);

        const int turnX = (stageX(SLOT_1) + terminalX(SLOT_1)) / 2;
        drawCouplingWire({
            { stageX(SLOT_1), MIDDLE_Y - STAGE_RADIUS },
            { stageX(SLOT_1), POSITIVE_Y },
            { turnX, POSITIVE_Y },
            { turnX, MIDDLE_Y },
            { gapX(SLOT_1), MIDDLE_Y },
            { gapX(SLOT_1), NEGATIVE_Y },
            { stageX(SLOT_2), NEGATIVE_Y },
            { stageX(SLOT_2), MIDDLE_Y + STAGE_RADIUS }
        });
        drawCouplingWire({
            { stageX(SLOT_2), MIDDLE_Y - STAGE_RADIUS },
            { stageX(SLOT_2), POSITIVE_Y },
            { terminalX(SLOT_1) + TERMINAL_RADIUS, POSITIVE_Y }
        });
        drawUnusedTerminals(SLOT_2);
    }

    ////////////////////////////////////////////////////////////////////////////
    // The parts of a card

    // the card, its slot and the power stage of the module
    void drawCard(Card card) {
        const int slotIndex = SLOTS[card];
        const int x1 = left + cardX(card);
        const int y1 = top + CARD_TOP;
        const int x2 = x1 + CARD_WIDTH - 1;
        const int y2 = top + CARD_BOTTOM - 1;

        const bool isEnabled = hasOutput(card);

        display::setColor(isEnabled ? COLOR_ID_LINE_STRONG : COLOR_ID_LINE);
        display::setBackColor(isEnabled ? COLOR_ID_SURFACE_RAISED : COLOR_ID_SURFACE);
        display::fillRoundedRect(x1, y1, x2, y2, 1, CARD_RADIUS, true, true);

        drawBadge(slotIndex, x1 + BADGE_MARGIN, y1 + BADGE_MARGIN);

        const int nameX = x1 + BADGE_MARGIN + BADGE_SIZE + BADGE_MARGIN;
        const Style *labelStyle = getStyle(STYLE_ID_UI_LABEL);
        uint16_t nameColor = isEnabled ? COLOR_ID_FG_MUTED : DISABLED_COLOR;
        drawText(
            g_slots[slotIndex]->moduleName, -1,
            nameX, y1 + BADGE_MARGIN, x2 - nameX, BADGE_SIZE,
            labelStyle, false, &nameColor
        );

        if (hasStage[card]) {
            drawPowerStage(card);
        } else {
            uint16_t color = DISABLED_COLOR;
            drawText("No power", -1, x1 + BADGE_MARGIN, top + MIDDLE_Y - 24, CARD_WIDTH - 2 * BADGE_MARGIN, 24, labelStyle, false, &color);
            drawText("output", -1, x1 + BADGE_MARGIN, top + MIDDLE_Y, CARD_WIDTH - 2 * BADGE_MARGIN, 24, labelStyle, false, &color);
        }
    }

    // the slot number as in the title of the slot view, in the color of the first
    // channel of the module
    void drawBadge(int slotIndex, int x, int y) {
        const auto savedSlotIndex = hmi::g_selectedSlotIndex;
        const auto savedChannelIndex = hmi::g_selectedChannelIndex;
        hmi::g_selectedSlotIndex = slotIndex;
        hmi::g_selectedChannelIndex = 0;

        const char text[] = { (char)('1' + slotIndex), 0 };
        uint16_t color = COLOR_ID_CHANNEL1_TEXT;
        uint16_t backgroundColor = COLOR_ID_CHANNEL1;
        drawText(text, -1, x, y, BADGE_SIZE, BADGE_SIZE, getStyle(STYLE_ID_UI_BADGE), false, &color, &backgroundColor);

        hmi::g_selectedSlotIndex = savedSlotIndex;
        hmi::g_selectedChannelIndex = savedChannelIndex;
    }

    // a circle with the symbol of direct current
    void drawPowerStage(Card card) {
        const int x = left + stageX(card);
        const int y = top + MIDDLE_Y;

        display::setColor(getWireColor(card));
        drawRing(x, y, STAGE_RADIUS);

        display::fillRect(x - 8, y - 4, x + 7, y - 3);
        for (int i = 0; i < 3; i++) {
            const int dashX = x - 8 + 6 * i;
            display::fillRect(dashX, y + 2, dashX + 3, y + 3);
        }
    }

    // the power stage on the terminals of its module
    void drawOwnOutput(Card card) {
        if (hasStage[card]) {
            drawStageWire(card, POSITIVE_Y);
            drawStageWire(card, NEGATIVE_Y);
            drawTerminals(card);
        }
    }

    void drawStageWire(Card card, int terminalY) {
        drawWire({
            { stageX(card), terminalY == POSITIVE_Y ? MIDDLE_Y - STAGE_RADIUS : MIDDLE_Y + STAGE_RADIUS },
            { stageX(card), terminalY },
            { terminalX(card) - TERMINAL_RADIUS, terminalY }
        }, getWireColor(card));
    }

    static uint16_t getWireColor(Card card) {
        return hasOutput(card) ? WIRE_COLOR : DISABLED_COLOR;
    }

    void drawTerminals(Card card) {
        drawTerminal(card, POSITIVE_Y, true);
        drawTerminal(card, NEGATIVE_Y, true);
    }

    // crossed out: nothing can be connected to them
    void drawUnusedTerminals(Card card) {
        drawTerminal(card, POSITIVE_Y, false);
        drawTerminal(card, NEGATIVE_Y, false);
    }

    void drawTerminal(Card card, int terminalY, bool isUsed) {
        const int x = left + terminalX(card);
        const int y = top + terminalY;

        display::setColor(isUsed && hasOutput(card) ? COLOR_ID_FG : DISABLED_COLOR);
        drawRing(x, y, TERMINAL_RADIUS);

        if (!isUsed) {
            const float line[] = { x - 9.0f, y + 9.0f, x + 9.0f, y - 9.0f };
            display::drawPolyline(line, 2, WIRE_WIDTH);
        } else {
            display::fillRect(x - 6, y - 1, x + 5, y);
            if (terminalY == POSITIVE_Y) {
                display::fillRect(x - 1, y - 6, x, y + 5);
            }
        }
    }

    void drawTerminalLabel(Card card, int terminalY, const char *text, uint16_t color, int xOffset = 0) {
        const int x = left + cardX(card) + LABEL_RIGHT_X + xOffset;
        const int y = top + (terminalY == POSITIVE_Y ? POSITIVE_Y + LABEL_DISTANCE : NEGATIVE_Y - LABEL_DISTANCE - LABEL_HEIGHT);
        const Style *style = getStyle(STYLE_ID_UI_LABEL);
        uint16_t textColor = hasOutput(card) ? color : DISABLED_COLOR;
        font::Font font = styleGetFont(style);
        const int textWidth = display::measureStr(text, -1, font);
        drawText(text, -1, x - textWidth, y, textWidth, LABEL_HEIGHT, style, false, &textColor);
    }

    ////////////////////////////////////////////////////////////////////////////
    // Lines, in the coordinates of the picture

    void drawJunction(int x, int y) {
        display::setBackColor(COUPLING_COLOR);
        display::fillRoundedRect(
            left + x - JUNCTION_RADIUS, top + y - JUNCTION_RADIUS,
            left + x + JUNCTION_RADIUS - 1, top + y + JUNCTION_RADIUS - 1,
            0, JUNCTION_RADIUS, false, true
        );
    }

    void drawCouplingWire(std::initializer_list<Point> points) {
        drawLines(points, COUPLING_WIRE_WIDTH, COUPLING_COLOR);
    }

    void drawWire(std::initializer_list<Point> points, uint16_t color) {
        drawLines(points, WIRE_WIDTH, color);
    }

    // horizontal and vertical lines with rounded corners
    void drawLines(std::initializer_list<Point> points, float lineWidth, uint16_t color) {
        const Point *p = points.begin();
        const int n = (int)points.size();

        display::Path path;
        path.moveTo((float)(left + p[0].x), (float)(top + p[0].y));
        for (int i = 1; i < n - 1; i++) {
            const Point in = { sign(p[i].x - p[i - 1].x), sign(p[i].y - p[i - 1].y) };
            const Point out = { sign(p[i + 1].x - p[i].x), sign(p[i + 1].y - p[i].y) };
            const float startAngle = atan2f((float)-out.y, (float)-out.x);
            const bool isClockwise = in.x * out.y - in.y * out.x > 0;
            path.arc(
                (float)(left + p[i].x + (out.x - in.x) * WIRE_RADIUS),
                (float)(top + p[i].y + (out.y - in.y) * WIRE_RADIUS),
                (float)WIRE_RADIUS, (float)WIRE_RADIUS,
                startAngle, startAngle + (isClockwise ? QUARTER_TURN : -QUARTER_TURN)
            );
        }
        path.lineTo((float)(left + p[n - 1].x), (float)(top + p[n - 1].y));

        display::setColor(color);
        display::strokePath(path, lineWidth);
    }

    // in the current color, the coordinates of the display
    static void drawRing(int x, int y, int radius) {
        display::fillRoundedRect(x - radius, y - radius, x + radius - 1, y + radius - 1, (int)WIRE_WIDTH, radius, true, false);
    }
};

} // namespace

void drawPicture(const WidgetCursor &widgetCursor, Type type) {
    drawRectangle(widgetCursor.x, widgetCursor.y, widgetCursor.w, widgetCursor.h, getStyle(widgetCursor.widget->style));
    Picture(widgetCursor).draw(type);
}

uint32_t getPictureState(Type type) {
    // FNV-1a
    uint32_t state = 2166136261u;
    auto add = [&](uint32_t value) {
        state = (state ^ value) * 16777619u;
    };
    add(type);
    for (int i = 0; i < NUM_CARDS; i++) {
        add(hasOutput((Card)i));
        add(labels_and_colors::getChannelColorOffset(ChannelAddress{ SLOTS[i], 0 }));
        for (const char *p = g_slots[SLOTS[i]]->moduleName; *p; p++) {
            add((uint8_t)*p);
        }
    }
    return state;
}

const char *getDescription(Type type) {
    switch (type) {
    case TYPE_COMMON_GROUND: return "Separate outputs with connected negative terminals.";
    case TYPE_SPLIT_RAILS: return "A positive and a negative supply with a common output (COM). Both outputs switch on and off together.";
    case TYPE_PARALLEL: return "Twice the current on the terminals of slot 1. The terminals of slot 2 are disconnected.";
    case TYPE_PARALLEL_1_3: return "Twice the current on the terminals of slot 1. The terminals of slot 4 are disconnected.";
    case TYPE_SERIES: return "Twice the voltage on the terminals of slot 1. Connect nothing to the terminals of slot 2.";
    default: return "Separate outputs, each on its own terminals.";
    }
}

} // namespace coupling
} // namespace eez
