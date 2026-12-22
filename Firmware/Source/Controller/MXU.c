// Header
//
#include "MXU.h"

// Includes
//
#include "DataTable.h"
#include "DeviceObjectDictionary.h"
#include "BCCIMHighLevel.h"
#include "xCCICommon.h"

// Variables
//
static bool MXU_LastNotReady = false;

// Functions
//
static bool MXU_Emulated()
{
	return DataTable[REG_EMULATION] ? true : false;
}
//--------------------------------------

bool MXU_LastCallNotReady()
{
	return MXU_LastNotReady;
}
//--------------------------------------

bool MXU_Call(Int16U Command)
{
	BHLError Error;

	MXU_LastNotReady = false;

	if(MXU_Emulated())
		return true;

	if(BHL_Call(MXU_NID, Command))
		return true;

	Error = BHL_GetError();
	if(Error.ErrorCode == ERR_USER &&
			(Error.Details == ERR_DEVICE_NOT_READY || Error.Details == ERR_OPERATION_BLOCKED))
		MXU_LastNotReady = true;

	return false;
}
//--------------------------------------

bool MXU_ReadRegister(Int16U Address, Int16U *Data)
{
	if(MXU_Emulated())
	{
		if(Data)
			*Data = 0;
		return true;
	}

	return BHL_ReadRegister(MXU_NID, Address, Data);
}
//--------------------------------------

bool MXU_IsReady()
{
	Int16U State = 0;

	if(MXU_Emulated())
		return true;

	if(!MXU_ReadRegister(REG_MXU_DEV_STATE, &State))
		return false;

	return (State == MXU_DS_ENABLED || State == MXU_DS_SAFETY_ACTIVE);
}
//--------------------------------------

bool MXU_InFault()
{
	Int16U State = 0;

	if(MXU_Emulated())
		return false;

	if(!MXU_ReadRegister(REG_MXU_DEV_STATE, &State))
		return false;

	return (State == MXU_DS_FAULT);
}
//--------------------------------------

MXUCommStatus MXU_CheckCommutation()
{
	Int16U State = 0;
	Int16U OpResult = 0;

	if(MXU_Emulated())
		return MXU_COMM_OK;

	if(!MXU_ReadRegister(REG_MXU_DEV_STATE, &State))
		return MXU_COMM_INTERFACE;

	if(State == MXU_DS_FAULT)
		return MXU_COMM_FAULT;

	if(!MXU_ReadRegister(REG_MXU_OP_RESULT, &OpResult))
		return MXU_COMM_INTERFACE;

	if(OpResult == OPRESULT_OK)
		return MXU_COMM_OK;

	if(OpResult == OPRESULT_FAIL)
		return MXU_COMM_PROBLEM;

	return MXU_COMM_IN_PROGRESS;
}
//--------------------------------------
