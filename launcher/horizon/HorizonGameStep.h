// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include <memory>

#include "horizon/HorizonBuilds.h"
#include "horizon/HorizonProcessStep.h"
#include "minecraft/auth/AuthSession.h"
#include "minecraft/launch/MinecraftTarget.h"

class MinecraftInstance;
namespace Horizon {
class ElyDiscoveryServer;
}

//! Starts Horizon's game (horizon-client of the build the earlier steps chose) the way Horizon's launch guide
//! describes for other launchers: the instance's game folder, the prepared resources, and a Microsoft or Ely.by
//! session on stdin (Ely.by with a services discovery document that points at Ely.by), or an offline name.
class HorizonGameStep : public HorizonProcessStep {
    Q_OBJECT

   public:
    HorizonGameStep(LaunchTask* parent,
                    MinecraftInstance* instance,
                    Horizon::LaunchContextPtr context,
                    AuthSessionPtr session,
                    MinecraftTarget::Ptr target);
    ~HorizonGameStep() override;

    void executeTask() override;
    //! Stops the Ely.by discovery server: the launch task (and this step) outlive the game.
    void finalize() override;

   private:
    MinecraftInstance* m_instance;
    Horizon::LaunchContextPtr m_context;
    AuthSessionPtr m_session;
    MinecraftTarget::Ptr m_target;
    std::unique_ptr<Horizon::ElyDiscoveryServer> m_discovery;
};
