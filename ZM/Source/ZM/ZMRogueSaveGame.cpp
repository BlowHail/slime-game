#include "ZMRogueSaveGame.h"

FString UZMRogueSaveGame::GetPrimarySlotName()
{
#if !UE_BUILD_SHIPPING && !UE_BUILD_TEST
    return TEXT("ZMRogueMetaV1_Dev");
#else
    return TEXT("ZMRogueMetaV1");
#endif
}

FString UZMRogueSaveGame::GetBackupSlotName()
{
    return GetPrimarySlotName() + TEXT("_Bak");
}
