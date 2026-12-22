#pragma once

#include "AssetDefinition/AssetDefinition_MediaSource.h"
#include "Factories/Factory.h"
#include "MagewellMediaSource.h"
#include "MagewellMediaSourceFactory.generated.h"

UCLASS()
class UMagewellMediaSourceFactory final : public UFactory
{
    GENERATED_BODY()
public:
    UMagewellMediaSourceFactory();
    virtual UObject* FactoryCreateNew(UClass* Class, UObject* Parent, FName Name, EObjectFlags Flags,
        UObject* Context, FFeedbackContext* Warn) override;
    virtual uint32 GetMenuCategories() const override;
    virtual bool ShouldShowInNewMenu() const override { return true; }
};

UCLASS()
class UAssetDefinition_MagewellMediaSource final : public UAssetDefinition_MediaSource
{
    GENERATED_BODY()
public:
    virtual FText GetAssetDisplayName() const override
    {
        return NSLOCTEXT("Magewell", "Source", "Magewell Media Source");
    }
    virtual TSoftClassPtr<UObject> GetAssetClass() const override { return UMagewellMediaSource::StaticClass(); }
    virtual TConstArrayView<FAssetCategoryPath> GetAssetCategories() const override
    {
        static const FAssetCategoryPath Paths[] = { FAssetCategoryPath(EAssetCategoryPaths::Media,
            NSLOCTEXT("Magewell", "Sources", "Media Sources + Outputs"), ECategoryMenuType::Section) };
        return Paths;
    }
};
