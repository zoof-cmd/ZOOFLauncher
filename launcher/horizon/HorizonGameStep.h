// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include <memory>

#include "horizon/HorizonProcessStep.h"
#include "minecraft/auth/AuthSession.h"
#include "minecraft/launch/MinecraftTarget.h"

class HorizonInstance;
namespace Horizon {
class ElyDiscoveryServer;
}

//! Starts Horizon's game (horizon-client) directly with this launcher's account, the way Horizon's launch guide
//! describes for other launchers: a Microsoft or Ely.by session on stdin (Ely.by with a services discovery
//! document that points at Ely.by), or an offline name. horizon-launcher is not involved.
class HorizonGameStep : public HorizonProcessStep {
    Q_OBJECT

   public:
    HorizonGameStep(LaunchTask* parent, HorizonInstance* instance, AuthSessionPtr session, MinecraftTarget::Ptr target);
    ~HorizonGameStep() override;

    void executeTask() override;
    //! Stops the Ely.by discovery server: the launch task (and this step) outlive the game.
    void finalize() override;

   private:
    HorizonInstance* m_instance;
    AuthSessionPtr m_session;
    MinecraftTarget::Ptr m_target;
    std::unique_ptr<Horizon::ElyDiscoveryServer> m_discovery;
};
