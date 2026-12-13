/*
 * Copyright (C) 2021, 2024 nukeykt
 *
 * This file is part of Nuked-SC55.
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 */
#include <algorithm>
#include <stdint.h>
#include <string.h>
#include "mcu.h"
#include "mcu_timer.h"

// MPX68K, 2026-12-13: defer counter updates until a register access or
// the next compare/overflow. All three times are in MCU cycles.
static uint64_t lastCycle, currentCycle, nextEvent;
static void syncTimers();
uint8_t timer_tempreg;

frt_t frt[3];
mcu_timer_t timer;

enum {
    REG_TCR = 0x00,
    REG_TCSR = 0x01,
    REG_FRCH = 0x02,
    REG_FRCL = 0x03,
    REG_OCRAH = 0x04,
    REG_OCRAL = 0x05,
    REG_OCRBH = 0x06,
    REG_OCRBL = 0x07,
    REG_ICRH = 0x08,
    REG_ICRL = 0x09,
};

void TIMER_Reset(void)
{
    lastCycle = currentCycle = nextEvent = 0;
    timer_tempreg = 0;
    memset(frt, 0, sizeof(frt));
    memset(&timer, 0, sizeof(timer));
}

void TIMER_Write(uint32_t address, uint8_t data)
{
    syncTimers();
    nextEvent = 0;
    uint32_t t = (address >> 4) - 1;
    if (t > 2)
        return;
    address &= 0x0f;
    frt_t *timer = &frt[t];
    switch (address)
    {
    case REG_TCR:
        timer->tcr = data;
        break;
    case REG_TCSR:
        timer->tcsr &= ~0xf;
        timer->tcsr |= data & 0xf;
        if ((data & 0x10) == 0 && (timer->status_rd & 0x10) != 0)
        {
            timer->tcsr &= ~0x10;
            timer->status_rd &= ~0x10;
            MCU_Interrupt_SetRequest(INTERRUPT_SOURCE_FRT0_FOVI + t * 4, 0);
        }
        if ((data & 0x20) == 0 && (timer->status_rd & 0x20) != 0)
        {
            timer->tcsr &= ~0x20;
            timer->status_rd &= ~0x20;
            MCU_Interrupt_SetRequest(INTERRUPT_SOURCE_FRT0_OCIA + t * 4, 0);
        }
        if ((data & 0x40) == 0 && (timer->status_rd & 0x40) != 0)
        {
            timer->tcsr &= ~0x40;
            timer->status_rd &= ~0x40;
            MCU_Interrupt_SetRequest(INTERRUPT_SOURCE_FRT0_OCIB + t * 4, 0);
        }
        break;
    case REG_FRCH:
    case REG_OCRAH:
    case REG_OCRBH:
    case REG_ICRH:
        timer_tempreg = data;
        break;
    case REG_FRCL:
        timer->frc = (timer_tempreg << 8) | data;
        break;
    case REG_OCRAL:
        timer->ocra = (timer_tempreg << 8) | data;
        break;
    case REG_OCRBL:
        timer->ocrb = (timer_tempreg << 8) | data;
        break;
    case REG_ICRL:
        timer->icr = (timer_tempreg << 8) | data;
        break;
    }
}

uint8_t TIMER_Read(uint32_t address)
{
    syncTimers();
    uint32_t t = (address >> 4) - 1;
    if (t > 2)
        return 0xff;
    address &= 0x0f;
    frt_t *timer = &frt[t];
    switch (address)
    {
    case REG_TCR:
        return timer->tcr;
    case REG_TCSR:
    {
        uint8_t ret = timer->tcsr;
        timer->status_rd |= timer->tcsr & 0xf0;
        //timer->status_rd |= 0xf0;
        return ret;
    }
    case REG_FRCH:
        timer_tempreg = timer->frc & 0xff;
        return timer->frc >> 8;
    case REG_OCRAH:
        timer_tempreg = timer->ocra & 0xff;
        return timer->ocra >> 8;
    case REG_OCRBH:
        timer_tempreg = timer->ocrb & 0xff;
        return timer->ocrb >> 8;
    case REG_ICRH:
        timer_tempreg = timer->icr & 0xff;
        return timer->icr >> 8;
    case REG_FRCL:
    case REG_OCRAL:
    case REG_OCRBL:
    case REG_ICRL:
        return timer_tempreg;
    }
    return 0xff;
}

void TIMER2_Write(uint32_t address, uint8_t data)
{
    syncTimers();
    nextEvent = 0;
    switch (address)
    {
    case DEV_TMR_TCR:
        timer.tcr = data;
        break;
    case DEV_TMR_TCSR:
        timer.tcsr &= ~0xf;
        timer.tcsr |= data & 0xf;
        if ((data & 0x20) == 0 && (timer.status_rd & 0x20) != 0)
        {
            timer.tcsr &= ~0x20;
            timer.status_rd &= ~0x20;
            MCU_Interrupt_SetRequest(INTERRUPT_SOURCE_TIMER_OVI, 0);
        }
        if ((data & 0x40) == 0 && (timer.status_rd & 0x40) != 0)
        {
            timer.tcsr &= ~0x40;
            timer.status_rd &= ~0x40;
            MCU_Interrupt_SetRequest(INTERRUPT_SOURCE_TIMER_CMIA, 0);
        }
        if ((data & 0x80) == 0 && (timer.status_rd & 0x80) != 0)
        {
            timer.tcsr &= ~0x80;
            timer.status_rd &= ~0x80;
            MCU_Interrupt_SetRequest(INTERRUPT_SOURCE_TIMER_CMIB, 0);
        }
        break;
    case DEV_TMR_TCORA:
        timer.tcora = data;
        break;
    case DEV_TMR_TCORB:
        timer.tcorb = data;
        break;
    case DEV_TMR_TCNT:
        timer.tcnt = data;
        break;
    }
}
uint8_t TIMER_Read2(uint32_t address)
{
    syncTimers();
    switch (address)
    {
    case DEV_TMR_TCR:
        return timer.tcr;
    case DEV_TMR_TCSR:
    {
        uint8_t ret = timer.tcsr;
        timer.status_rd |= timer.tcsr & 0xe0;
        return ret;
    }
    case DEV_TMR_TCORA:
        return timer.tcora;
    case DEV_TMR_TCORB:
        return timer.tcorb;
    case DEV_TMR_TCNT:
        return timer.tcnt;
    }
    return 0xff;
}

// Advance a prescaled counter over [lastCycle, endCycle). A compare tests the
// old value, then the counter clears or increments. Jump over runs of plain
// increments and return the first cycle where another flag could be set.
template<typename Counter>
static uint64_t advanceCounter(uint64_t endCycle, unsigned shift, Counter &counter,
                               Counter compareA, Counter compareB, bool clearA, bool clearB,
                               uint8_t &status, uint8_t control, uint8_t overflowBit, unsigned irqA)
{
    const uint64_t mask = (1ull << shift) - 1;
    uint64_t tick = (lastCycle + mask) >> shift;
    const uint64_t endTick = (endCycle + mask) >> shift;
    const bool advanced = tick < endTick;
    const unsigned maxValue = Counter(-1);
    for (;;)
    {
        unsigned match = maxValue;
        if (compareA >= counter) match = compareA;
        if (compareB >= counter && compareB < match) match = compareB;
        const uint64_t matchTick = tick + (match - counter);
        if (matchTick >= endTick)
        {
            counter += endTick - tick;
            // Both timers order their vectors A, B, overflow, and their
            // status bits overflow, A, B (starting at bit 4 or bit 5).
            const unsigned requests = status & control & (overflowBit * 7);
            // Enabling an already latched flag takes effect on the next tick.
            if (requests && !advanced) return tick << shift;
            if (requests & overflowBit) MCU_Interrupt_SetRequest(irqA + 2, 1);
            if (requests & (overflowBit << 1)) MCU_Interrupt_SetRequest(irqA, 1);
            if (requests & (overflowBit << 2)) MCU_Interrupt_SetRequest(irqA + 1, 1);
            return matchTick << shift;
        }
        tick = matchTick + 1;
        if (match == compareA) status |= overflowBit << 1;
        if (match == compareB) status |= overflowBit << 2;
        const bool clear = (clearA && match == compareA) || (clearB && match == compareB);
        if (!clear && match == maxValue) status |= overflowBit;
        counter = clear ? 0 : match + 1;
    }
}

static void syncTimers()
{
    if (lastCycle == currentCycle) return;
    // The timer clock runs at half the MCU clock. Include that factor
    // in each prescaler shift (zero denotes a stopped 8-bit timer).
    const unsigned external = mcu_mk1 ? 3 : 2;
    const unsigned frtShifts[] = {3, 4, 6, external};
    const unsigned timerShifts[] = {0, 4, 7, 11, 0, external, external, external};
    nextEvent = UINT64_MAX;
    for (unsigned i = 0; i < 3; ++i)
    {
        frt_t &t = frt[i];
        const uint64_t next = advanceCounter(currentCycle, frtShifts[t.tcr & 3],
            t.frc, t.ocra, t.ocrb, t.tcsr & 1, false, t.tcsr, t.tcr, 0x10, INTERRUPT_SOURCE_FRT0_OCIA + i * 4);
        nextEvent = std::min(nextEvent, next);
    }
    const unsigned shift = timerShifts[timer.tcr & 7];
    if (shift)
    {
        const uint64_t next = advanceCounter(currentCycle, shift, timer.tcnt, timer.tcora, timer.tcorb,
            (timer.tcr & 24) == 8, (timer.tcr & 24) == 16, timer.tcsr, timer.tcr, 0x20, INTERRUPT_SOURCE_TIMER_CMIA);
        nextEvent = std::min(nextEvent, next);
    }
    lastCycle = currentCycle;
}

void TIMER_Clock(uint64_t cycles)
{
    currentCycle = cycles;
    if (cycles > nextEvent) syncTimers();
}
