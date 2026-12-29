#include "MagewellMediaSourceFactory.h"
#include "AssetTypeCategories.h"

UMagewellMediaSourceFactory::UMagewellMediaSourceFactory()
{
    SupportedClass = UMagewellMediaSource::StaticClass();
    bCreateNew = true;
    bEditAfterNew = true;
}

UObject* UMagewellMediaSourceFactory::FactoryCreateNew(UClass* Class, UObject* Parent, FName Name,
    EObjectFlags Flags, UObject*, FFeedbackContext*)
{
    return NewObject<UMagewellMediaSource>(Parent, Class, Name, Flags);
}

uint32 UMagewellMediaSourceFactory::GetMenuCategories() const
{
    return EAssetTypeCategories::Media;
}
