#include "ZMRogueSaveGame.h"
#include "Misc/CommandLine.h"

FString UZMRogueSaveGame::GetPrimarySlotName()
{
#if !UE_BUILD_SHIPPING && !UE_BUILD_TEST
    if (FParse::Param(FCommandLine::Get(), TEXT("Play01B")) || FParse::Param(FCommandLine::Get(), TEXT("Play01BSmoke")))
        return TEXT("Play01B_Isolated");
    return TEXT("ZMRogueMetaV1_Dev");
#else
    return TEXT("ZMRogueMetaV1");
#endif
}

FString UZMRogueSaveGame::GetBackupSlotName()
{
    return GetPrimarySlotName() + TEXT("_Bak");
}
