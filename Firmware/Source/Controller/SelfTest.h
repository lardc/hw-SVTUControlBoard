#ifndef __SELFTEST_H
#define __SELFTEST_H

// Includes
//
#include "stdinc.h"

// Functions
//
void SELFTEST_Start();
void SELFTEST_Process();
void SELFTEST_Abort();
void SELFTEST_Reset();
bool SELFTEST_IsActive();

#endif // __SELFTEST_H
