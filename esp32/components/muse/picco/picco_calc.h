#pragma once
/* Calculator + units pure logic (Harry: big buttons, tip/split). */
#include <stdbool.h>
#include <math.h>

static inline double picco_calc_apply(double a, char op, double b, bool *ok)
{
    *ok = true;
    switch (op) {
    case '+': return a + b;
    case '-': return a - b;
    case '*': return a * b;
    case '/': if (b == 0) { *ok = false; return 0; } return a / b;
    case '%': return a * b / 100.0;   /* a % of b / tip amount */
    default: *ok = false; return a;
    }
}
/* Unit conversions: kind 0 C->F,1 F->C,2 km->mi,3 mi->km,4 kg->lb,
 * 5 lb->kg,6 L->gal,7 gal->L,8 cm->in,9 in->cm,10 cup->ml,11 ml->cup */
static inline double picco_calc_unit(int kind, double v)
{
    switch (kind) {
    case 0: return v * 9.0 / 5.0 + 32.0;
    case 1: return (v - 32.0) * 5.0 / 9.0;
    case 2: return v * 0.621371;
    case 3: return v / 0.621371;
    case 4: return v * 2.20462;
    case 5: return v / 2.20462;
    case 6: return v * 0.264172;
    case 7: return v / 0.264172;
    case 8: return v / 2.54;
    case 9: return v * 2.54;
    case 10: return v * 236.588;
    case 11: return v / 236.588;
    default: return v;
    }
}
static inline const char *picco_calc_unit_label(int kind)
{
    static const char *const L[12] = {
        "C>F", "F>C", "km>mi", "mi>km", "kg>lb", "lb>kg",
        "L>gal", "gal>L", "cm>in", "in>cm", "cup>ml", "ml>cup"};
    return (kind >= 0 && kind < 12) ? L[kind] : "?";
}
/* RSSI -30..-90 -> 0..100 quality for Wi-Fi graph/heatmap. */
static inline int picco_wifi_quality(int rssi)
{
    if (rssi >= -30) return 100;
    if (rssi <= -90) return 0;
    return (rssi + 90) * 100 / 60;
}
