// FETMTestWorld: the throwaway game world every ETM automation test builds on (T-0049). Derive from it and spawn
// what the test needs in the constructor.
// Destroying a world only marks it dead: its scene keeps its GPU reservations until garbage collection, and a full
// test run used to pile them up past the 256 GB address budget. So this collects garbage as it goes.
#pragma once

#include "CoreMinimal.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Engine/Engine.h"
#include "Engine/World.h"
#include "UObject/UObjectGlobals.h"

struct FETMTestWorld
{
	UWorld* World = nullptr;

	explicit FETMTestWorld(const TCHAR* Name = TEXT("ETMTestWorld"))
	{
		World = UWorld::CreateWorld(EWorldType::Game, false, Name);
		FWorldContext& Context = GEngine->CreateNewWorldContext(EWorldType::Game);
		Context.SetCurrentWorld(World);
		World->InitializeActorsForPlay(FURL());
		World->BeginPlay();
		World->SetBegunPlay(true); // no game mode, so mark it begun or spawned actors skip BeginPlay
	}

	~FETMTestWorld()
	{
		World->EndPlay(EEndPlayReason::Quit);
		World->SetBegunPlay(false);
		GEngine->DestroyWorldContext(World);
		World->DestroyWorld(false);
		World = nullptr;
		CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
	}

	FETMTestWorld(const FETMTestWorld&) = delete;
	FETMTestWorld& operator=(const FETMTestWorld&) = delete;
};

#endif // WITH_DEV_AUTOMATION_TESTS
