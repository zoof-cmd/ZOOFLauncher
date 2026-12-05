// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include "ui/pages/modplatform/ModPage.h"
#include "ui/pages/modplatform/ResourcePackPage.h"
#include "ui/pages/modplatform/ShaderPackPage.h"

namespace ResourceDownload {

//! Horizon's mod index (HorizonMirrorAPI) in the download dialogs of Horizon instances.
namespace HorizonMirror {
static inline QString displayName()
{
    return "Horizon";
}
static inline QIcon icon()
{
    return QIcon::fromTheme("launcher");
}
static inline QString id()
{
    return "horizon-mirror";
}
static inline QString debugName()
{
    return "Horizon";
}
static inline QString metaEntryBase()
{
    return "HorizonPacks";
}
}  // namespace HorizonMirror

//! Custom mod sources from user-configured URLs.
namespace CustomModSource {
static inline QString displayName()
{
    return "Custom sources";
}
static inline QIcon icon()
{
    return QIcon::fromTheme("folder-download");
}
static inline QString id()
{
    return "custom-mod-source";
}
static inline QString debugName()
{
    return "CustomModSource";
}
static inline QString metaEntryBase()
{
    return "CustomModSource";
}
}  // namespace CustomModSource

class HorizonModPage : public ModPage {
    Q_OBJECT
   public:
    static HorizonModPage* create(ModDownloadDialog* dialog, BaseInstance& instance) { return ModPage::create<HorizonModPage>(dialog, instance); }

    HorizonModPage(ModDownloadDialog* dialog, BaseInstance& instance);
    ~HorizonModPage() override = default;

    bool shouldDisplay() const override { return true; }

    inline auto displayName() const -> QString override { return HorizonMirror::displayName(); }
    inline auto icon() const -> QIcon override { return HorizonMirror::icon(); }
    inline auto id() const -> QString override { return HorizonMirror::id(); }
    inline auto debugName() const -> QString override { return HorizonMirror::debugName(); }
    inline auto metaEntryBase() const -> QString override { return HorizonMirror::metaEntryBase(); }
    inline auto helpPage() const -> QString override { return ""; }

    std::unique_ptr<ModFilterWidget> createFilterWidget() override;
};

class CustomModSourcePage : public ModPage {
    Q_OBJECT
   public:
    static CustomModSourcePage* create(ModDownloadDialog* dialog, BaseInstance& instance) { return ModPage::create<CustomModSourcePage>(dialog, instance); }

    CustomModSourcePage(ModDownloadDialog* dialog, BaseInstance& instance);
    ~CustomModSourcePage() override = default;

    bool shouldDisplay() const override { return true; }

    inline auto displayName() const -> QString override { return CustomModSource::displayName(); }
    inline auto icon() const -> QIcon override { return CustomModSource::icon(); }
    inline auto id() const -> QString override { return CustomModSource::id(); }
    inline auto debugName() const -> QString override { return CustomModSource::debugName(); }
    inline auto metaEntryBase() const -> QString override { return CustomModSource::metaEntryBase(); }
    inline auto helpPage() const -> QString override { return ""; }

    std::unique_ptr<ModFilterWidget> createFilterWidget() override;
};

class HorizonResourcePackPage : public ResourcePackResourcePage {
    Q_OBJECT
   public:
    static HorizonResourcePackPage* create(ResourcePackDownloadDialog* dialog, BaseInstance& instance)
    {
        return ResourcePackResourcePage::create<HorizonResourcePackPage>(dialog, instance);
    }

    HorizonResourcePackPage(ResourcePackDownloadDialog* dialog, BaseInstance& instance);
    ~HorizonResourcePackPage() override = default;

    bool shouldDisplay() const override { return true; }

    inline auto displayName() const -> QString override { return HorizonMirror::displayName(); }
    inline auto icon() const -> QIcon override { return HorizonMirror::icon(); }
    inline auto id() const -> QString override { return HorizonMirror::id(); }
    inline auto debugName() const -> QString override { return HorizonMirror::debugName(); }
    inline auto metaEntryBase() const -> QString override { return HorizonMirror::metaEntryBase(); }
    inline auto helpPage() const -> QString override { return ""; }
};

class HorizonShaderPackPage : public ShaderPackResourcePage {
    Q_OBJECT
   public:
    static HorizonShaderPackPage* create(ShaderPackDownloadDialog* dialog, BaseInstance& instance)
    {
        return ShaderPackResourcePage::create<HorizonShaderPackPage>(dialog, instance);
    }

    HorizonShaderPackPage(ShaderPackDownloadDialog* dialog, BaseInstance& instance);
    ~HorizonShaderPackPage() override = default;

    bool shouldDisplay() const override { return true; }

    inline auto displayName() const -> QString override { return HorizonMirror::displayName(); }
    inline auto icon() const -> QIcon override { return HorizonMirror::icon(); }
    inline auto id() const -> QString override { return HorizonMirror::id(); }
    inline auto debugName() const -> QString override { return HorizonMirror::debugName(); }
    inline auto metaEntryBase() const -> QString override { return HorizonMirror::metaEntryBase(); }
    inline auto helpPage() const -> QString override { return ""; }
};

}  // namespace ResourceDownload
