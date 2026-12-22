#ifndef __MXU_H
#define __MXU_H

// Includes
//
#include "stdinc.h"

// MXU CAN Node ID
#define MXU_NID								20

// Команды MXU
#define ACT_MXU_COMM_NONE					110	// Отключение всех реле, шины PMXU на PE
#define ACT_MXU_COMM_DIAG_COUPLE_L			130	// Коммутация пары силовых контакторов PWR_L
#define ACT_MXU_COMM_DIAG_COUPLE_C			131	// Коммутация пары силовых контакторов PWR_C
#define ACT_MXU_COMM_DIAG_COUPLE_H			132	// Коммутация пары силовых контакторов PWR_H

// Регистры MXU
#define REG_MXU_DEV_STATE					96
#define REG_MXU_FAULT_REASON				97
#define REG_MXU_PROBLEM						100
#define REG_MXU_OP_RESULT					101

// Состояния MXU
#define MXU_DS_FAULT						1
#define MXU_DS_ENABLED						3
#define MXU_DS_SAFETY_ACTIVE				4

// Fault MXU
#define MXU_DF_PMXU_INTERFACE				2
#define MXU_DF_PMXU							3
#define MXU_DF_PMXU_FAILED_TO_FINISH		4

// Problem MXU
#define MXU_PROBLEM_PMXU_NOT_READY			2

// Результат вызова команды MXU
typedef enum __MXUCallStatus
{
	MXU_CALL_OK = 0,
	MXU_CALL_NOT_READY,
	MXU_CALL_FAULT,
	MXU_CALL_INTERFACE
} MXUCallStatus;

// Результат опроса коммутации
typedef enum __MXUCommStatus
{
	MXU_COMM_IN_PROGRESS = 0,
	MXU_COMM_OK,
	MXU_COMM_FAULT,
	MXU_COMM_PROBLEM,
	MXU_COMM_INTERFACE
} MXUCommStatus;

// Functions
//
MXUCallStatus MXU_Call(Int16U Command);
bool MXU_ReadRegister(Int16U Address, Int16U *Data);
MXUCommStatus MXU_CheckCommutation();

#endif // __MXU_H
