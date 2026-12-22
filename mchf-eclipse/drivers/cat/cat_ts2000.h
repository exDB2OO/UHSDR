/*  -*-  mode: c; tab-width: 4; indent-tabs-mode: t; c-basic-offset: 4; coding: utf-8  -*-  */
/************************************************************************************
 **                                                                                 **
 **                                  UHSDR                                          **
 **                                                                                 **
 **  File name:    cat_ts2000.h                                                     **
 **  Description:  Kenwood TS-2000 style ASCII CAT protocol (subset), hardware      **
 **                independent. Header-only on purpose: no Makefile change needed.  **
 **  Licence:      GNU GPLv3                                                        **
 ************************************************************************************/

#ifndef __CAT_TS2000_H
#define __CAT_TS2000_H

#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

/*
 * Supported commands (answers follow the TS-2000 PC command reference):
 *   ID;            -> ID019;
 *   AI; AIn;       -> AI0;   (n accepted, no auto information is ever sent)
 *   PS; PSn;       -> PS1;
 *   FA; FAnnnnnnnnnnn;   VFO A frequency in Hz, 11 digits
 *   FB; FBnnnnnnnnnnn;   VFO B frequency in Hz, 11 digits
 *   FR; FRn;       RX VFO (0 = A, 1 = B)
 *   FT; FTn;       TX VFO (0 = A, 1 = B); FT != FR means split
 *   MD; MDn;       1 LSB, 2 USB, 3 CW, 4 FM, 5 AM, 6 FSK, 7 CW-R, 9 FSK-R
 *   IF;            38 byte status answer
 *   PC; PCnnn;     output power in whole watts. The mcHF only has a few fixed power levels, so the
 *                  value is mapped to the nearest level (set) and reported as whole watts (read),
 *                  see the callbacks in cat_driver.c
 *   RG; RGnnn;     RF gain 000...255, see the callbacks in cat_driver.c for what it controls
 *   TX; TX0; TX1;  PTT on
 *   RX; RX0;       PTT off
 * Everything else is answered with "?;"
 */

/*
 * NOTE: <stdbool.h> is deliberately NOT included. The including file must already
 * provide bool/true/false (UHSDR defines its own bool, a second definition would
 * clash with the prototypes in cat_driver.h).
 */

#define TS2000_MAX_CMD  (24)    // longest accepted command incl. ';'
#define TS2000_MAX_RESP (48)    // longest answer we ever produce incl. ';'

typedef struct
{
    // frequency access works for ANY of the two VFOs (active or not), mode/PTT relate to the active one
    uint32_t (*get_freq_hz)(bool vfo_b);
    void     (*set_freq_hz)(bool vfo_b, uint32_t hz);
    char     (*get_mode)(void);          // returns TS-2000 mode digit '1'...'9'
    bool     (*set_mode)(char md);       // takes TS-2000 mode digit, false if not possible
    bool     (*get_tx)(void);
    void     (*set_tx)(bool on);
    bool     (*get_vfo_b)(void);         // true if VFO B is active
    void     (*set_vfo_b)(bool vfo_b);   // makes the given VFO active
    bool     (*get_split)(void);
    void     (*set_split)(bool on);
    int      (*get_rf_gain)(void);       // RF gain 0...255
    void     (*set_rf_gain)(int rg);     // 0...255
    int      (*get_power_w)(void);       // output power in whole watts
    void     (*set_power_w)(int watts);  // request power, driver picks the nearest level
} Ts2000_Ops;

static inline size_t Ts2000_Put(char* out, size_t outmax, const char* s)
{
    size_t n = strlen(s);
    if (n >= outmax)
    {
        return 0;
    }
    memcpy(out, s, n + 1);
    return n;
}

static inline size_t Ts2000_Error(char* out, size_t outmax)
{
    return Ts2000_Put(out, outmax, "?;");
}

// parses up to 11 decimal digits, returns false if empty, too long or not numeric
static inline bool Ts2000_ParseDigits(const char* p, size_t len, uint32_t* value)
{
    bool ok = len > 0 && len <= 11;
    uint64_t v = 0;
    for (size_t i = 0; ok && i < len; i++)
    {
        if (p[i] >= '0' && p[i] <= '9')
        {
            v = v * 10 + (uint64_t)(p[i] - '0');
        }
        else
        {
            ok = false;
        }
    }
    if (ok)
    {
        if (v > 0xFFFFFFFFULL)
        {
            ok = false;
        }
        else
        {
            *value = (uint32_t)v;
        }
    }
    return ok;
}

/**
 * @brief processes ONE command, cmd points to the first letter, len includes the ';'
 * @return number of bytes written to out (0 = no answer, set commands never answer)
 */
static inline size_t Ts2000_Process(const Ts2000_Ops* ops,
        const char* cmd, size_t len, char* out, size_t outmax)
{
    size_t retval = 0;

    if (len < 3 || cmd[len - 1] != ';' || outmax < TS2000_MAX_RESP)
    {
        return Ts2000_Error(out, outmax);
    }

    const char c0 = cmd[0];
    const char c1 = cmd[1];
    const char* par = &cmd[2];
    const size_t plen = len - 3;        // parameter length without code and ';'
    char buf[TS2000_MAX_RESP];

    if (c0 == 'I' && c1 == 'D')
    {
        retval = (plen == 0) ? Ts2000_Put(out, outmax, "ID019;") : Ts2000_Error(out, outmax);
    }
    else if (c0 == 'A' && c1 == 'I')
    {
        // no auto information is supported, so AI is always 0, setting is accepted silently
        retval = (plen == 0) ? Ts2000_Put(out, outmax, "AI0;") : 0;
    }
    else if (c0 == 'P' && c1 == 'S')
    {
        retval = (plen == 0) ? Ts2000_Put(out, outmax, "PS1;") : 0;
    }
    else if (c0 == 'F' && (c1 == 'A' || c1 == 'B'))
    {
        const bool vfo_b = (c1 == 'B');
        if (plen == 0)
        {
            snprintf(buf, sizeof(buf), "F%c%011lu;", c1, (unsigned long)ops->get_freq_hz(vfo_b));
            retval = Ts2000_Put(out, outmax, buf);
        }
        else
        {
            uint32_t hz;
            if (Ts2000_ParseDigits(par, plen, &hz) && hz != 0)
            {
                ops->set_freq_hz(vfo_b, hz);
            }
            else
            {
                retval = Ts2000_Error(out, outmax);
            }
        }
    }
    else if (c0 == 'F' && (c1 == 'R' || c1 == 'T'))
    {
        const bool rx_b = ops->get_vfo_b();
        const bool split = ops->get_split();
        if (plen == 0)
        {
            const bool tx_b = split ? !rx_b : rx_b;
            snprintf(buf, sizeof(buf), "F%c%c;", c1, ((c1 == 'R') ? rx_b : tx_b) ? '1' : '0');
            retval = Ts2000_Put(out, outmax, buf);
        }
        else if (plen == 1 && (par[0] == '0' || par[0] == '1'))
        {
            const bool want_b = (par[0] == '1');
            if (c1 == 'R')
            {
                if (want_b != rx_b)
                {
                    ops->set_vfo_b(want_b);
                }
            }
            else
            {
                // FT: TX VFO different from the RX VFO means split
                if ((want_b != rx_b) != split)
                {
                    ops->set_split(want_b != rx_b);
                }
            }
        }
        else
        {
            retval = Ts2000_Error(out, outmax);
        }
    }
    else if (c0 == 'M' && c1 == 'D')
    {
        if (plen == 0)
        {
            snprintf(buf, sizeof(buf), "MD%c;", ops->get_mode());
            retval = Ts2000_Put(out, outmax, buf);
        }
        else if (plen != 1 || ops->set_mode(par[0]) == false)
        {
            retval = Ts2000_Error(out, outmax);
        }
    }
    else if (c0 == 'I' && c1 == 'F')
    {
        if (plen == 0)
        {
            const bool vfo_b = ops->get_vfo_b();
            // IF P1(freq,11) P2(step,4) P3(RIT/XIT freq,6) P4(RIT,1) P5(XIT,1) P6(1) P7(mem ch,2)
            //    P8(TX/RX,1) P9(mode,1) P10(VFO,1) P11(scan,1) P12(split,1) P13(tone,1) P14(tone no,2) P15(1)
            snprintf(buf, sizeof(buf), "IF%011lu%04u%s%c%c%c%02u%c%c%c%c%c%c%02u%c;",
                    (unsigned long)ops->get_freq_hz(vfo_b),
                    0u, "+00000",
                    '0', '0', '0', 0u,
                    ops->get_tx() ? '1' : '0',
                    ops->get_mode(),
                    vfo_b ? '1' : '0',
                    '0',
                    ops->get_split() ? '1' : '0',
                    '0', 0u, '0');
            retval = Ts2000_Put(out, outmax, buf);
        }
        else
        {
            retval = Ts2000_Error(out, outmax);
        }
    }
    else if (c0 == 'P' && c1 == 'C')
    {
        if (plen == 0)
        {
            snprintf(buf, sizeof(buf), "PC%03d;", ops->get_power_w());
            retval = Ts2000_Put(out, outmax, buf);
        }
        else
        {
            uint32_t w;
            if (plen <= 3 && Ts2000_ParseDigits(par, plen, &w))
            {
                ops->set_power_w((int)w);
            }
            else
            {
                retval = Ts2000_Error(out, outmax);
            }
        }
    }
    else if (c0 == 'R' && c1 == 'G')
    {
        if (plen == 0)
        {
            snprintf(buf, sizeof(buf), "RG%03d;", ops->get_rf_gain());
            retval = Ts2000_Put(out, outmax, buf);
        }
        else
        {
            uint32_t rg;
            if (plen <= 3 && Ts2000_ParseDigits(par, plen, &rg) && rg <= 255)
            {
                ops->set_rf_gain((int)rg);
            }
            else
            {
                retval = Ts2000_Error(out, outmax);
            }
        }
    }
    else if (c0 == 'T' && c1 == 'X')
    {
        if (plen <= 1)
        {
            ops->set_tx(true);
        }
        else
        {
            retval = Ts2000_Error(out, outmax);
        }
    }
    else if (c0 == 'R' && c1 == 'X')
    {
        if (plen <= 1)
        {
            ops->set_tx(false);
        }
        else
        {
            retval = Ts2000_Error(out, outmax);
        }
    }
    else
    {
        retval = Ts2000_Error(out, outmax);
    }
    return retval;
}

#endif
