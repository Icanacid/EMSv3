#ifndef CONFIG_H
#define CONFIG_H

// #define DEBUG

// #define BMS_HV
#define BMS_LV

#if defined(BMS_HV)
#define MAX_CELL 63
#else
#define MAX_CELL 16
#endif

#define CELL_PER_FRAME 16

#endif  // CONFIG_H