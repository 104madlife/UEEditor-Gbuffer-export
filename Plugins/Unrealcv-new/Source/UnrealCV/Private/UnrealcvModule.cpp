#include "Runtime/Core/Public/Misc/CommandLine.h"
#include "Runtime/Core/Public/Misc/Parse.h"
#include "Runtime/Engine/Classes/Engine/Engine.h"
#include "Runtime/Core/Public/Modules/ModuleInterface.h"
#include "Modules/ModuleManager.h"

#include "UnrealcvServer.h"
#include "UnrealcvLog.h"
#include "UnixTcpServer.h"

class FUnrealCVPlugin : public IModuleInterface
{
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
};

IMPLEMENT_MODULE(FUnrealCVPlugin, UnrealCV)

void FUnrealCVPlugin::StartupModule()
{
	const FString Commandline = FCommandLine::Get();
	const bool bIsDedicatedServer = IsRunningDedicatedServer();
	const bool bIsCommandlet = IsRunningCommandlet();
	const bool bLooksLikeCook = Commandline.Contains(TEXT("cookcommandlet"), ESearchCase::IgnoreCase) ||
		Commandline.Contains(TEXT("run=cook"), ESearchCase::IgnoreCase);
	if (bIsDedicatedServer || bIsCommandlet || bLooksLikeCook)
	{
		UE_LOG(LogUnrealCV, Display, TEXT("Skipping UnrealCV startup in non-runtime environment (DedicatedServer=%s, Commandlet=%s, CookLikeCommandline=%s)."),
			bIsDedicatedServer ? TEXT("true") : TEXT("false"),
			bIsCommandlet ? TEXT("true") : TEXT("false"),
			bLooksLikeCook ? TEXT("true") : TEXT("false"));
		return;
	}

	UE_LOG(LogUnrealCV, Display, TEXT("Starting UnrealCV runtime module."));

	FUnrealcvServer& Server = FUnrealcvServer::Get();
	Server.RegisterCommandHandlers();
	if (!Server.EnsureTcpServer())
	{
		UE_LOG(LogUnrealCV, Error, TEXT("Failed to initialize UnrealCV runtime transport."));
		return;
	}

	FServerConfig& Config = Server.GetMutableConfig();

	int32 OverridePort = Config.Port;
	if (FParse::Value(FCommandLine::Get(), TEXT("UnrealCVPort"), OverridePort))
	{
		UE_LOG(LogUnrealCV, Warning, TEXT("Overriding listening port to %d"), OverridePort);
		Config.Port = OverridePort;
	}

	int32 OverrideWidth = Config.Width;
	if (FParse::Value(FCommandLine::Get(), TEXT("UnrealCVWidth"), OverrideWidth))
	{
		UE_LOG(LogUnrealCV, Warning, TEXT("Overriding width to %d"), OverrideWidth);
		Config.Width = OverrideWidth;
	}

	int32 OverrideHeight = Config.Height;
	if (FParse::Value(FCommandLine::Get(), TEXT("UnrealCVHeight"), OverrideHeight))
	{
		UE_LOG(LogUnrealCV, Warning, TEXT("Overriding height to %d"), OverrideHeight);
		Config.Height = OverrideHeight;
	}

	float OverrideFOV = Config.FOV;
	if (FParse::Value(FCommandLine::Get(), TEXT("UnrealCVFOV"), OverrideFOV))
	{
		UE_LOG(LogUnrealCV, Warning, TEXT("Overriding FOV to %f"), OverrideFOV);
		Config.FOV = OverrideFOV;
	}

	bool bOverrideEnableInput = Config.bEnableInput;
	if (FParse::Bool(FCommandLine::Get(), TEXT("UnrealCVEnableInput"), bOverrideEnableInput))
	{
		UE_LOG(LogUnrealCV, Warning, TEXT("Overriding EnableInput to %s"), bOverrideEnableInput ? TEXT("true") : TEXT("false"));
		Config.bEnableInput = bOverrideEnableInput;
	}

	bool bOverrideExitOnFailure = Config.bExitOnFailure;
	if (FParse::Bool(FCommandLine::Get(), TEXT("UnrealCVExitOnFailure"), bOverrideExitOnFailure))
	{
		UE_LOG(LogUnrealCV, Warning, TEXT("Overriding ExitOnFailure to %s"), bOverrideExitOnFailure ? TEXT("true") : TEXT("false"));
		Config.bExitOnFailure = bOverrideExitOnFailure;
	}

	const bool bStartSuccess = Server.GetTcpServer()->Start(Config.Port);
	if (!bStartSuccess)
	{
		UE_LOG(LogUnrealCV, Warning, TEXT("Failed to start network server"));
		if (Config.bExitOnFailure)
		{
			UE_LOG(LogUnrealCV, Warning, TEXT("Requesting exit"));
			FGenericPlatformMisc::RequestExit(false);
		}
	}
}

void FUnrealCVPlugin::ShutdownModule()
{
	if (!FUnrealcvServer::IsInitialized())
	{
		UE_LOG(LogUnrealCV, Display, TEXT("UnrealCV module shutdown: server was never initialized."));
		return;
	}

	UE_LOG(LogUnrealCV, Display, TEXT("UnrealCV module shutdown: tearing down runtime server."));
	if (FUnrealcvServer* Server = FUnrealcvServer::TryGet())
	{
		Server->Shutdown();
	}
	FUnrealcvServer::Destroy();
}
