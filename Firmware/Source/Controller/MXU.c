// Header
//
#include "MXU.h"

// Includes
//
#include "DataTable.h"
#include "DeviceObjectDictionary.h"
#include "BCCIMHighLevel.h"
#include "xCCICommon.h"

// Functions
//
static bool MXU_Emulated()
{
	return DataTable[REG_EMULATION] ? true : false;
}
//--------------------------------------

MXUCallStatus MXU_Call(Int16U Command)
{
	BHLError Error;

	if(MXU_Emulated())
		return MXU_CALL_OK;

	if(BHL_Call(MXU_NID, Command))
		return MXU_CALL_OK;

	Error = BHL_GetError();
	if(Error.ErrorCode == ERR_USER)
	{
		if(Error.Details == ERR_DEVICE_NOT_READY)
			return MXU_CALL_NOT_READY;
		if(Error.Details == ERR_OPERATION_BLOCKED)
			return MXU_CALL_FAULT;
	}

	return MXU_CALL_INTERFACE;
}
//--------------------------------------

bool MXU_ReadRegister(Int16U Address, Int16U *Data)
{
	if(MXU_Emulated())
	{
		if(Data)
		{
			if(Address == REG_MXU_DEV_STATE)
				*Data = MXU_DS_ENABLED;
			else if(Address == REG_MXU_OP_RESULT)
				*Data = OPRESULT_OK;
			else
				*Data = 0;
		}
		return true;
	}

	return BHL_ReadRegister(MXU_NID, Address, Data);
}
//--------------------------------------

MXUCommStatus MXU_CheckCommutation()
{
	Int16U State = 0;
	Int16U OpResult = 0;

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
