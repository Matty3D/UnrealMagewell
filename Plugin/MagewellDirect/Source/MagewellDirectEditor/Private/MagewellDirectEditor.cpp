#include "Modules/ModuleManager.h"
#include "MagewellMediaSource.h"
#include "MediaPlayer.h"
#include "Framework/Docking/TabManager.h"
#include "Framework/Application/SlateApplication.h"
#include "UObject/UObjectIterator.h"
#include "Widgets/Docking/SDockTab.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/SBoxPanel.h"

namespace MagewellMonitor
{
const FName TabId(TEXT("MagewellSignalMonitor"));

class SMonitor final : public SCompoundWidget
{
public:
    SLATE_BEGIN_ARGS(SMonitor) {}
    SLATE_END_ARGS()

    void Construct(const FArguments&)
    {
        ChildSlot
        [
            SNew(SBorder).Padding(16)
            [
                SNew(SScrollBox)
                + SScrollBox::Slot()[SAssignNew(Rows,SVerticalBox)]
            ]
        ];
        Refresh(0,0);
        RegisterActiveTimer(0.5f,FWidgetActiveTimerDelegate::CreateSP(this,&SMonitor::Refresh));
    }

private:
    TSharedPtr<SVerticalBox> Rows;
    FString Previous;

    EActiveTimerReturnType Refresh(double, float)
    {
        // Read cached snapshots only. Opening the monitor must never start capture.
        TArray<TPair<FString,FMagewellCaptureStatus>> Active;
        FString Key;
        for (TObjectIterator<UMediaPlayer> It; It; ++It)
        {
            if (!IsValid(*It) || It->IsTemplate() || It->GetPlayerName() != TEXT("MagewellDirect")) continue;
            auto Status = UMagewellMediaSource::GetCaptureStatus(*It);
            if (Status.SignalState == EMagewellSignalState::Inactive) continue;
            const FString Name = It->GetName() + TEXT("   ") + It->GetUrl();
            Key += Name + Status.Summary;
            Active.Emplace(Name,MoveTemp(Status));
        }
        if (Key.IsEmpty()) Key = TEXT("Empty");
        if (Previous == Key) return EActiveTimerReturnType::Continue;
        Previous = Key;
        Rows->ClearChildren();
        if (Active.IsEmpty())
            Rows->AddSlot().AutoHeight()[SNew(STextBlock).Text(NSLOCTEXT("Magewell","Empty",
                "Open a local Magewell SDI source on a Media Plate or Media Player to see its signal." )).AutoWrapText(true)];
        for (const auto& Entry : Active)
        {
            const auto& Status = Entry.Value;
            const bool bLocked = Status.SignalState == EMagewellSignalState::Locked;
            const FLinearColor Tint = bLocked && Status.UsbSize.X > 0 && !Status.bReopenToMatch && !Status.bUsingFallback ?
                FLinearColor(0.25f,0.95f,0.5f) : FLinearColor(1.f,0.64f,0.22f);
            Rows->AddSlot().AutoHeight().Padding(0,4)
                [SNew(STextBlock).Text(FText::FromString(Entry.Key)).AutoWrapText(true)];
            Rows->AddSlot().AutoHeight().Padding(0,0,0,12)
                [SNew(STextBlock).Text(FText::FromString(Status.Summary)).ColorAndOpacity(Tint).AutoWrapText(true)];
        }
        return EActiveTimerReturnType::Continue;
    }
};

class FModule final : public IModuleInterface
{
public:
    void StartupModule() override
    {
        if (!IsRunningCommandlet() && FSlateApplication::IsInitialized())
            FGlobalTabmanager::Get()->RegisterNomadTabSpawner(TabId,
                FOnSpawnTab::CreateLambda([](const FSpawnTabArgs&)
                {
                    return SNew(SDockTab).TabRole(ETabRole::NomadTab)[SNew(SMonitor)];
                })).SetDisplayName(NSLOCTEXT("Magewell","Monitor","Magewell Signal Monitor"));
    }
    void ShutdownModule() override
    {
        if (!FSlateApplication::IsInitialized()) return;
        if (auto Tab = FGlobalTabmanager::Get()->FindExistingLiveTab(TabId)) Tab->RequestCloseTab();
        FGlobalTabmanager::Get()->UnregisterNomadTabSpawner(TabId);
    }
};
}

IMPLEMENT_MODULE(MagewellMonitor::FModule, MagewellDirectEditor)
