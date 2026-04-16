#pragma once

#include "Modules/ModuleManager.h"

class FGBufferCaptureModule : public IModuleInterface
{
public:
    virtual void StartupModule() override;
    virtual void ShutdownModule() override;
};
