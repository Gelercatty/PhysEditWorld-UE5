#include "sim.h"
#include "Modules/ModuleManager.h"
#include "ReplayCapture/ReplayTrajectoryCaptureBootstrap.h"

class FSimModule final : public IModuleInterface
{
public:
	virtual void StartupModule() override
	{
		UE_LOG(LogTemp, Display, TEXT("PhysEditWorld runtime loaded"));
		ReplayCaptureBootstrap = MakeUnique<FReplayTrajectoryCaptureBootstrap>();
		ReplayCaptureBootstrap->Startup();
	}

	virtual void ShutdownModule() override
	{
		if (ReplayCaptureBootstrap)
		{
			ReplayCaptureBootstrap->Shutdown();
			ReplayCaptureBootstrap.Reset();
		}
	}

private:
	TUniquePtr<FReplayTrajectoryCaptureBootstrap> ReplayCaptureBootstrap;
};

IMPLEMENT_MODULE(FSimModule, sim)
