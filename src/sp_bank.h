// Written by tools/bank.py: do not edit.
#pragma once
#include "sp_params.h"
namespace sp {
struct Value { int id; float value; };
struct Program { const char* name; const Value* values; int count; };
static constexpr Value prog_00[] = { {0,-5.0000f}, {4,1.0000f}, {5,2.0000f} };
static constexpr Value prog_01[] = { {0,-2.1000f}, {1,78.0000f}, {5,3.0000f}, {6,4.0000f}, {11,16.0000f} };
static constexpr Value prog_02[] = { {0,-3.1000f}, {1,64.0000f}, {4,3.0000f}, {5,2.0000f}, {6,9.0000f}, {8,42.0000f}, {11,20.0000f} };
static constexpr Value prog_03[] = { {0,-4.7000f}, {1,66.0000f}, {4,4.0000f}, {5,5.0000f}, {6,2.0000f}, {9,34.0000f}, {11,26.0000f}, {60,66.0000f} };
static constexpr Value prog_04[] = { {0,-5.2000f}, {4,5.0000f}, {5,4.0000f}, {6,1.0000f}, {9,32.0000f}, {11,28.0000f}, {60,70.0000f} };
static constexpr Value prog_05[] = { {0,-4.4000f}, {1,80.0000f}, {4,6.0000f}, {5,8.0000f}, {6,9.0000f}, {8,18.0000f}, {41,55.0000f} };
static constexpr Value prog_06[] = { {0,-4.6000f}, {4,7.0000f}, {6,8.0000f}, {11,18.0000f} };
static constexpr Value prog_07[] = { {0,-4.9000f}, {1,58.0000f}, {4,8.0000f}, {5,7.0000f}, {6,6.0000f}, {10,34.0000f}, {11,22.0000f}, {60,40.0000f} };
static constexpr Value prog_08[] = { {0,-3.2000f}, {4,9.0000f}, {5,2.0000f}, {6,6.0000f}, {11,22.0000f}, {55,45.0000f}, {60,62.0000f} };
static constexpr Value prog_09[] = { {0,-4.0000f}, {4,10.0000f}, {6,4.0000f}, {8,14.0000f}, {9,10.0000f}, {39,32.0000f} };
static constexpr Value prog_10[] = { {0,-4.3000f}, {4,11.0000f}, {5,12.0000f}, {6,1.0000f}, {8,6.0000f}, {9,40.0000f}, {11,22.0000f} };
static constexpr Value prog_11[] = { {0,-4.3000f}, {4,12.0000f}, {5,11.0000f}, {8,4.0000f}, {9,30.0000f}, {11,14.0000f} };
static constexpr Value prog_12[] = { {0,-2.2000f}, {3,1.0000f}, {4,1.0000f}, {5,2.0000f}, {11,22.0000f} };
static constexpr Value prog_13[] = { {0,-1.8000f}, {1,60.0000f}, {3,1.0000f}, {4,4.0000f}, {5,2.0000f}, {7,56.0000f}, {10,38.0000f}, {11,34.0000f}, {60,78.0000f}, {61,62.0000f} };
static constexpr Value prog_14[] = { {0,-3.7000f}, {3,1.0000f}, {4,7.0000f}, {5,10.0000f}, {6,1.0000f}, {8,16.0000f}, {11,14.0000f} };
static constexpr Value prog_15[] = { {0,-3.8000f}, {1,52.0000f}, {3,3.0000f}, {5,6.0000f}, {6,8.0000f}, {10,30.0000f}, {11,24.0000f}, {56,14.0000f}, {57,4.0000f} };
static constexpr Value prog_16[] = { {0,-4.2000f}, {3,1.0000f}, {4,5.0000f}, {5,10.0000f}, {6,4.0000f}, {9,45.0000f}, {11,46.0000f}, {33,-12.0000f}, {55,60.0000f}, {60,90.0000f}, {61,35.0000f} };
static constexpr Value prog_17[] = { {0,-4.2000f}, {3,1.0000f}, {4,11.0000f}, {5,5.0000f}, {6,1.0000f}, {7,42.0000f}, {8,8.0000f}, {9,48.0000f}, {11,40.0000f}, {60,82.0000f} };
static constexpr Value prog_18[] = { {0,-0.5000f}, {3,1.0000f}, {5,2.0000f}, {7,38.0000f}, {11,24.0000f}, {32,-30.0000f}, {33,12.0000f}, {35,30.0000f}, {55,60.0000f} };
static constexpr Value prog_19[] = { {0,-4.5000f}, {1,62.0000f}, {3,1.0000f}, {4,10.0000f}, {5,10.0000f}, {6,6.0000f}, {31,-4.0000f}, {32,-25.0000f}, {33,7.0000f}, {34,5.0000f}, {35,25.0000f}, {52,22.0000f} };
static constexpr Value prog_20[] = { {0,-2.2000f}, {1,70.0000f}, {4,3.0000f}, {5,9.0000f}, {6,4.0000f}, {11,30.0000f}, {42,7.0000f}, {48,0.0000f}, {60,74.0000f} };
static constexpr Value prog_21[] = { {0,-3.8000f}, {1,60.0000f}, {4,4.0000f}, {6,5.0000f}, {11,26.0000f}, {48,2.0000f}, {56,18.0000f} };
static constexpr Value prog_22[] = { {0,-2.2000f}, {3,1.0000f}, {4,9.0000f}, {5,4.0000f}, {6,2.0000f}, {7,40.0000f}, {8,60.0000f}, {9,62.0000f}, {11,40.0000f}, {42,7.0000f}, {55,60.0000f}, {60,86.0000f}, {62,30.0000f} };
static constexpr Value prog_23[] = { {0,-0.9000f}, {1,68.0000f}, {11,20.0000f}, {55,55.0000f}, {62,55.0000f} };
static constexpr Value prog_24[] = { {0,-3.9000f}, {1,60.0000f}, {4,1.0000f}, {5,7.0000f}, {6,11.0000f}, {10,40.0000f}, {11,48.0000f}, {60,30.0000f}, {61,60.0000f} };
static constexpr Value prog_25[] = { {0,-3.2000f}, {3,1.0000f}, {4,12.0000f}, {5,11.0000f}, {6,10.0000f}, {7,30.0000f}, {8,2.0000f}, {9,36.0000f}, {11,16.0000f}, {56,34.0000f}, {58,48.0000f}, {59,36.0000f} };
static constexpr Value prog_26[] = { {0,-9.0000f}, {1,70.0000f}, {4,10.0000f}, {5,6.0000f}, {6,4.0000f}, {8,10.0000f}, {52,58.0000f}, {53,2.0000f} };
static constexpr Value prog_27[] = { {0,-2.2000f}, {3,1.0000f}, {4,6.0000f}, {5,9.0000f}, {6,2.0000f}, {8,12.0000f}, {41,62.0000f}, {50,80.0000f}, {52,18.0000f} };
static constexpr Value prog_28[] = { {0,-3.4000f}, {1,44.0000f}, {4,4.0000f}, {5,3.0000f}, {6,1.0000f}, {10,48.0000f}, {11,20.0000f}, {39,42.0000f}, {43,72.0000f}, {44,52.0000f}, {45,38.0000f}, {47,45.0000f} };
static constexpr Value prog_29[] = { {0,-1.3000f}, {1,56.0000f}, {5,9.0000f}, {6,4.0000f}, {10,55.0000f}, {11,24.0000f}, {43,60.0000f}, {65,55.0000f}, {70,1.0000f} };
static constexpr Value prog_30[] = { {0,-4.3000f}, {4,1.0000f}, {5,11.0000f}, {6,10.0000f}, {10,50.0000f}, {11,26.0000f}, {56,12.0000f}, {63,45.0000f}, {69,1.0000f}, {70,1.0000f} };
static constexpr Value prog_31[] = { {0,-2.9000f}, {3,1.0000f}, {4,11.0000f}, {5,12.0000f}, {6,5.0000f}, {8,4.0000f}, {9,26.0000f}, {11,22.0000f}, {46,80.0000f}, {64,70.0000f}, {70,1.0000f} };
static constexpr Value prog_32[] = { {0,-3.7000f}, {1,58.0000f}, {4,10.0000f}, {5,7.0000f}, {6,6.0000f}, {11,18.0000f}, {66,38.0000f}, {69,2.0000f}, {70,1.0000f} };
static constexpr Value prog_33[] = { {0,-2.7000f}, {3,1.0000f}, {4,5.0000f}, {5,2.0000f}, {6,4.0000f}, {10,44.0000f}, {11,38.0000f}, {43,48.0000f}, {60,80.0000f}, {67,62.0000f}, {70,1.0000f} };
static constexpr Value prog_34[] = { {0,-6.0000f}, {4,0.0000f}, {5,0.0000f}, {6,0.0000f}, {11,8.0000f} };
static constexpr Value prog_35[] = { {0,-2.2000f}, {10,0.0000f}, {11,0.0000f}, {39,0.0000f}, {40,0.0000f}, {41,0.0000f}, {43,0.0000f}, {44,0.0000f}, {45,0.0000f}, {47,0.0000f}, {55,0.0000f} };
static constexpr Program factoryBank[] = {
    { "Rainy Day Flute", prog_00, 3 },
    { "Three Violins", prog_01, 5 },
    { "Lonely Cello", prog_02, 7 },
    { "Grey Choir", prog_03, 8 },
    { "High Choir", prog_04, 7 },
    { "Brass Section", prog_05, 7 },
    { "Clarinet Alone", prog_06, 4 },
    { "Late Tenor", prog_07, 8 },
    { "Whole Orchestra", prog_08, 7 },
    { "Parlour Organ", prog_09, 6 },
    { "Tape Vibes", prog_10, 7 },
    { "Nylon On Tape", prog_11, 6 },
    { "Between Stations", prog_12, 5 },
    { "Court Of Rain", prog_13, 10 },
    { "Reed And Pipe", prog_14, 7 },
    { "Night Bus Brass", prog_15, 9 },
    { "Cathedral Frame", prog_16, 11 },
    { "Bells In Fog", prog_17, 10 },
    { "Octave Strings", prog_18, 9 },
    { "Fifths On A Reel", prog_19, 12 },
    { "Half Speed Cello", prog_20, 9 },
    { "Double Speed Choir", prog_21, 7 },
    { "Endless Orchestra", prog_22, 13 },
    { "Seaside Ensemble", prog_23, 5 },
    { "Spring Tank Flute", prog_24, 9 },
    { "Echo Guitar", prog_25, 12 },
    { "Overdriven Organ", prog_26, 8 },
    { "Played Hard", prog_27, 9 },
    { "Attic Tapes", prog_28, 12 },
    { "Left In The Sun", prog_29, 9 },
    { "Flat Battery", prog_30, 10 },
    { "Tired Springs", prog_31, 11 },
    { "Hand On The Crank", prog_32, 9 },
    { "Leaning Head", prog_33, 11 },
    { "Your Own Tapes", prog_34, 5 },
    { "Init", prog_35, 11 }
};
}
