// Header
//
#include "SelfTest.h"

// Includes
//
#include "Controller.h"
#include "Logic.h"
#include "MXU.h"
#include "DataTable.h"
#include "DeviceObjectDictionary.h"
#include "LowLevel.h"
#include "Constraints.h"
#include "Global.h"
#include "Board.h"
#include "SysConfig.h"
#include "ZwDMA.h"
#include "math.h"

// Definitions
//
#define PMXU_DIAG_CURRENT				1000.0f
#define PMXU_DIAG_PULSE_DURATION		1.0f
#define PMXU_DIAG_IT_ALLOWED_ERROR		10.0f
#define MXU_CAN_REQUEST_DELAY			20
#define MXU_COMM_TIMEOUT				3500

// Types
//
typedef enum __PMXUDiagState
{
	PDS_None = 0,
	PDS_WaitReady,
	PDS_CommPair,
	PDS_WaitComm,
	PDS_ConfigPulse,
	PDS_WaitConfig,
	PDS_StartPulse,
	PDS_WaitPulse,
	PDS_CheckResult,
	PDS_ResetComm,
	PDS_WaitReset,
	PDS_WaitNextReady
} PMXUDiagState;

typedef struct __PMXUDiagPair
{
	Int16U Command;
	Int16U PairNumber;
	Int16U ResultReg;
	Int16U RefReg;
} PMXUDiagPair;

// Constants
//
static const PMXUDiagPair PMXU_DiagPairs[3] =
{
	{ACT_MXU_COMM_DIAG_COUPLE_L, 1, REG_PMXU_DIAG_R_L, REG_PMXU_DIAG_R_REF_L},
	{ACT_MXU_COMM_DIAG_COUPLE_C, 2, REG_PMXU_DIAG_R_C, REG_PMXU_DIAG_R_REF_C},
	{ACT_MXU_COMM_DIAG_COUPLE_H, 3, REG_PMXU_DIAG_R_H, REG_PMXU_DIAG_R_REF_H}
};

// Variables
//
static bool PMXUDiagActive = false;
static PMXUDiagState PMXUDiagProcessState = PDS_None;
static Int16U PairIndex = 0;
static Int64U Timeout = 0;
static Int64U CANRequestPause = 0;
static float SavedPulseDuration = 0;
static float UtResult = 0, UtCh2Result = 0, ItResult = 0;
static float SyncTime = 0, OscSyncTime = 0;
static Int16U ItSyncIndex = 0, UtSyncIndex = 0;
static bool SyncTimeoutReached = false;

// Forward functions
//
static void SELFTEST_Reset();
static void SELFTEST_Abort();
static void SELFTEST_FailProblem(Int16U Problem);
static void SELFTEST_FailFault(Int16U Fault);
static void SELFTEST_HandleMXUCall(MXUCallStatus Status);
static void SELFTEST_HandleMXUCommStatus(MXUCommStatus Status, bool AfterPairCommand);
static void SELFTEST_HandleLCSUWait(Int64U WaitTimeout);
static bool SELFTEST_CheckPulseResults();

// Functions
//
static void SELFTEST_Reset()
{
	PMXUDiagActive = false;
	PMXUDiagProcessState = PDS_None;
	PairIndex = 0;
	Timeout = 0;
	CANRequestPause = 0;
	SyncTimeoutReached = false;
}
//--------------------------------------

static void SELFTEST_Abort()
{
	if(!PMXUDiagActive)
		return;

	DataTable[REG_PULSE_DURATION] = SavedPulseDuration;
	DataTable[REG_PMXU_DIAG_PAIR] = 0;
	CONTROL_ResetHardware();
	MXU_Call(ACT_MXU_COMM_NONE);
	SELFTEST_Reset();
}
//--------------------------------------

void SELFTEST_Start()
{
	SELFTEST_Reset();

	if(!DataTable[REG_PMXU_DIAG_ENABLE])
	{
		DataTable[REG_OP_RESULT] = OPRESULT_OK;
		CONTROL_SetDeviceState(DS_Ready, SS_None);
		return;
	}

	if((Int16U)DataTable[REG_PULSE_SHAPE] != SHAPE_TRAPEZ)
	{
		DataTable[REG_OP_RESULT] = OPRESULT_FAIL;
		CONTROL_SetDeviceState(DS_Ready, SS_None);
		return;
	}

	DataTable[REG_PMXU_DIAG_R_L] = 0;
	DataTable[REG_PMXU_DIAG_R_C] = 0;
	DataTable[REG_PMXU_DIAG_R_H] = 0;
	DataTable[REG_PMXU_DIAG_PAIR] = 0;

	PMXUDiagActive = true;
	PairIndex = 0;
	SavedPulseDuration = DataTable[REG_PULSE_DURATION];
	Timeout = CONTROL_TimeCounter + DataTable[REG_LCSU_LONG_TIMEOUT];
	PMXUDiagProcessState = PDS_WaitReady;
}
//--------------------------------------

void SELFTEST_Process()
{
	MXUCommStatus CommStatus;
	MXUCallStatus CallStatus;
	Int16U MXUState = 0;

	if(!PMXUDiagActive)
		return;

	if(CONTROL_State != DS_InProcess || SUB_State != SS_PMXU_DIAG)
	{
		SELFTEST_Abort();
		return;
	}

	switch(PMXUDiagProcessState)
	{
		case PDS_WaitReady:
			if(!(LOGIC_AreLCSUInStateX(LCSU_Ready) || DataTable[REG_EMULATION]))
				SELFTEST_HandleLCSUWait(Timeout);
			else if(CONTROL_TimeCounter >= CANRequestPause)
			{
				CANRequestPause = CONTROL_TimeCounter + MXU_CAN_REQUEST_DELAY;

				if(!MXU_ReadRegister(REG_MXU_DEV_STATE, &MXUState))
					SELFTEST_FailFault(DF_MXU_INTERFACE);
				else if(MXUState == MXU_DS_ENABLED || MXUState == MXU_DS_SAFETY_ACTIVE)
					PMXUDiagProcessState = PDS_CommPair;
				else if(MXUState == MXU_DS_FAULT)
					SELFTEST_HandleMXUCommStatus(MXU_COMM_FAULT, false);
				else if(CONTROL_TimeCounter > Timeout)
					SELFTEST_FailProblem(PROBLEM_MXU_NOT_READY);
			}
			else if(CONTROL_TimeCounter > Timeout)
				SELFTEST_FailProblem(PROBLEM_MXU_NOT_READY);
			break;

		case PDS_CommPair:
			DataTable[REG_PMXU_DIAG_PAIR] = PMXU_DiagPairs[PairIndex].PairNumber;
			CallStatus = MXU_Call(PMXU_DiagPairs[PairIndex].Command);
			if(CallStatus == MXU_CALL_OK)
			{
				Timeout = CONTROL_TimeCounter + MXU_COMM_TIMEOUT;
				CANRequestPause = 0;
				PMXUDiagProcessState = PDS_WaitComm;
			}
			else
				SELFTEST_HandleMXUCall(CallStatus);
			break;

		case PDS_WaitComm:
			if(CONTROL_TimeCounter <= Timeout)
			{
				if(CONTROL_TimeCounter >= CANRequestPause)
				{
					CANRequestPause = CONTROL_TimeCounter + MXU_CAN_REQUEST_DELAY;
					CommStatus = MXU_CheckCommutation();
					if(CommStatus == MXU_COMM_OK)
						PMXUDiagProcessState = PDS_ConfigPulse;
					else if(CommStatus != MXU_COMM_IN_PROGRESS)
						SELFTEST_HandleMXUCommStatus(CommStatus, true);
				}
			}
			else
				SELFTEST_FailFault(DF_PMXU_DIAG);
			break;

		case PDS_ConfigPulse:
			if(LOGIC_DistributeCurrent(PMXU_DIAG_CURRENT))
			{
				LOGIC_SelectCurrentRange(PMXU_DIAG_CURRENT);
				LL_AnalogInputsSelfTest(false);
				DataTable[REG_PULSE_DURATION] = PMXU_DIAG_PULSE_DURATION;

				if(LOGIC_WriteLCSUConfig())
				{
					if(LOGIC_CallCommandForLCSU(ACT_LCSU_PULSE_CONFIG))
					{
						if(LOGIC_UpdateProblemsOrFaults() && LOGIC_NoIssuesFromLCSU())
						{
							Timeout = CONTROL_TimeCounter + TIMEOUT_LCSU_SHORT;
							PMXUDiagProcessState = PDS_WaitConfig;
						}
						else
							SELFTEST_Abort();
					}
					else
						SELFTEST_Abort();
				}
				else
					SELFTEST_Abort();
			}
			else
				SELFTEST_FailFault(DF_LCSU_CURRENT_CONFIG);
			break;

		case PDS_WaitConfig:
			if(LOGIC_AreLCSUInStateX(LCSU_PulseConfigReady))
			{
				if(!LOGIC_GetLCSURiseRate())
				{
					SELFTEST_Abort();
					break;
				}

				LOGIC_CalcSyncTime(&SyncTime, &OscSyncTime);
				DataTable[REG_PULSE_DURATION] = SavedPulseDuration;

				UtResult = UtCh2Result = ItResult = 0.0f;
				ItSyncIndex = UtSyncIndex = 0;
				SyncTimeoutReached = false;
				PMXUDiagProcessState = PDS_StartPulse;
			}
			else
				SELFTEST_HandleLCSUWait(Timeout);
			break;

		case PDS_StartPulse:
			LOGIC_StartPulse();
			CONTROL_StartSyncTimers(SyncTime, OscSyncTime);
			CONTROL_Timeout = CONTROL_TimeCounter + DataTable[REG_SVTU_WAIT_FINISH_TIME];
			PMXUDiagProcessState = PDS_WaitPulse;
			break;

		case PDS_WaitPulse:
			if(CONTROL_TimeCounter < CONTROL_Timeout)
			{
				if(CONTROL_OscTurnOnEvent)
				{
					CONTROL_OscTurnOnEvent = false;
					LL_SyncScope(true);
					UtSyncIndex = VALUES_POWER_DMA_SIZE - DMA_ReadDataCount(DMA_ADC_UT_CH);
					ItSyncIndex = VALUES_POWER_DMA_SIZE - DMA_ReadDataCount(DMA_ADC_IT_CH);
				}

				if(CONTROL_SyncTimeoutEvent)
				{
					CONTROL_SyncTimeoutEvent = false;
					SyncTimeoutReached = true;
					LL_SyncScope(false);
					LL_SyncLCSU(false);
				}

				if(SyncTimeoutReached)
					if(LOGIC_FinishProcess())
						PMXUDiagProcessState = PDS_CheckResult;
			}
			else
				SELFTEST_FailFault(DF_SVTU_WAIT_TIMEOUT);
			break;

		case PDS_CheckResult:
			CONTROL_SaveDataToEndpoint();

			if(LOGIC_UpdateProblemsOrFaults() && LOGIC_NoIssuesFromLCSU())
			{
				LOGIC_GetResults(&UtResult, &UtCh2Result, &ItResult, UtSyncIndex, ItSyncIndex);
				LOGIC_SaveResults(UtResult, ItResult);

				if(SELFTEST_CheckPulseResults())
					PMXUDiagProcessState = PDS_ResetComm;
			}
			else
				SELFTEST_Abort();
			break;

		case PDS_ResetComm:
			CallStatus = MXU_Call(ACT_MXU_COMM_NONE);
			if(CallStatus == MXU_CALL_OK)
			{
				Timeout = CONTROL_TimeCounter + MXU_COMM_TIMEOUT;
				CANRequestPause = 0;
				PMXUDiagProcessState = PDS_WaitReset;
			}
			else
				SELFTEST_HandleMXUCall(CallStatus);
			break;

		case PDS_WaitReset:
			if(CONTROL_TimeCounter <= Timeout)
			{
				if(CONTROL_TimeCounter >= CANRequestPause)
				{
					CANRequestPause = CONTROL_TimeCounter + MXU_CAN_REQUEST_DELAY;
					CommStatus = MXU_CheckCommutation();
					if(CommStatus == MXU_COMM_OK)
					{
						if(PairIndex < 2)
						{
							PairIndex++;
							Timeout = CONTROL_TimeCounter + DataTable[REG_LCSU_LONG_TIMEOUT];
							CANRequestPause = 0;
							PMXUDiagProcessState = PDS_WaitNextReady;
						}
						else
						{
							DataTable[REG_PMXU_DIAG_PAIR] = 0;
							DataTable[REG_OP_RESULT] = OPRESULT_OK;
							SELFTEST_Reset();
							CONTROL_SetDeviceState(DS_Ready, SS_None);
						}
					}
					else if(CommStatus != MXU_COMM_IN_PROGRESS)
						SELFTEST_HandleMXUCommStatus(CommStatus, false);
				}
			}
			else
				SELFTEST_FailFault(DF_PMXU_DIAG);
			break;

		case PDS_WaitNextReady:
			if(LOGIC_AreLCSUInStateX(LCSU_Ready))
				PMXUDiagProcessState = PDS_WaitReady;
			else
				SELFTEST_HandleLCSUWait(Timeout);
			break;

		default:
			break;
	}
}
//--------------------------------------

static void SELFTEST_FailProblem(Int16U Problem)
{
	SELFTEST_Abort();
	CONTROL_FinishedWithProblem(Problem);
}
//--------------------------------------

static void SELFTEST_FailFault(Int16U Fault)
{
	SELFTEST_Abort();
	CONTROL_SwitchToFault(Fault);
}
//--------------------------------------

static void SELFTEST_HandleMXUCall(MXUCallStatus Status)
{
	if(Status == MXU_CALL_NOT_READY)
		SELFTEST_FailProblem(PROBLEM_MXU_NOT_READY);
	else if(Status == MXU_CALL_FAULT)
		SELFTEST_FailFault(DF_MXU_FAULT);
	else
		SELFTEST_FailFault(DF_MXU_INTERFACE);
}
//--------------------------------------

static void SELFTEST_HandleMXUCommStatus(MXUCommStatus Status, bool AfterPairCommand)
{
	Int16U MXUFault = 0;
	Int16U MXUProblem = 0;

	if(Status == MXU_COMM_INTERFACE)
	{
		SELFTEST_FailFault(DF_MXU_INTERFACE);
		return;
	}

	if(Status == MXU_COMM_FAULT)
	{
		if(!MXU_ReadRegister(REG_MXU_FAULT_REASON, &MXUFault))
		{
			SELFTEST_FailFault(DF_MXU_INTERFACE);
			return;
		}

		if(AfterPairCommand && MXUFault == MXU_DF_PMXU)
			SELFTEST_FailProblem(PROBLEM_PMXU_DIAG_CONTACTOR);
		else if(MXUFault == MXU_DF_PMXU_INTERFACE || MXUFault == MXU_DF_PMXU_FAILED_TO_FINISH ||
				MXUFault == MXU_DF_PMXU)
			SELFTEST_FailFault(DF_PMXU_DIAG);
		else
			SELFTEST_FailFault(DF_MXU_FAULT);
		return;
	}

	if(Status == MXU_COMM_PROBLEM)
	{
		if(!MXU_ReadRegister(REG_MXU_PROBLEM, &MXUProblem))
		{
			SELFTEST_FailFault(DF_MXU_INTERFACE);
			return;
		}

		if(MXUProblem == MXU_PROBLEM_PMXU_NOT_READY)
			SELFTEST_FailProblem(PROBLEM_MXU_NOT_READY);
		else
			SELFTEST_FailFault(DF_PMXU_DIAG);
	}
}
//--------------------------------------

static void SELFTEST_HandleLCSUWait(Int64U WaitTimeout)
{
	if(LOGIC_IsLCSUInFaultOrDisabled())
	{
		if(LOGIC_UpdateProblemsOrFaults() && LOGIC_NoIssuesFromLCSU())
			SELFTEST_FailFault(DF_LCSU_UNEXPECTED_STATE);
		else
			SELFTEST_Abort();
	}
	else if(CONTROL_TimeCounter > WaitTimeout)
		SELFTEST_FailFault(DF_LCSU_STATE_TIMEOUT);
}
//--------------------------------------

static bool SELFTEST_CheckPulseResults()
{
	float R = 0;
	float RRef = DataTable[PMXU_DiagPairs[PairIndex].RefReg];

	if(fabsf((ItResult - PMXU_DIAG_CURRENT) / PMXU_DIAG_CURRENT) * 100.0f > PMXU_DIAG_IT_ALLOWED_ERROR)
	{
		SELFTEST_FailFault(DF_PMXU_DIAG_IT);
		return false;
	}

	if(DataTable[REG_PMXU_DIAG_UT_MIN] && UtResult < DataTable[REG_PMXU_DIAG_UT_MIN])
	{
		SELFTEST_FailProblem(PROBLEM_PMXU_DIAG_POT_OPEN);
		return false;
	}

	R = (UtResult / 1000.0f) / ItResult;
	DataTable[PMXU_DiagPairs[PairIndex].ResultReg] = R;

	if(RRef && R > RRef)
	{
		SELFTEST_FailProblem(PROBLEM_PMXU_DIAG_R_HIGH);
		return false;
	}

	return true;
}
//--------------------------------------
