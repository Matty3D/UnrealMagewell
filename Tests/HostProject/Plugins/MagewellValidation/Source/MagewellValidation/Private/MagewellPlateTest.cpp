#include "CoreMinimal.h"
#include "AssetCompilingManager.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Components/StaticMeshComponent.h"
#include "DynamicRHI.h"
#include "Editor.h"
#include "EditorViewportClient.h"
#include "Engine/TextureRenderTarget2D.h"
#include "TextureResource.h"
#include "Factories/Factory.h"
#include "Engine/World.h"
#include "ImageUtils.h"
#include "Framework/Docking/TabManager.h"
#include "Widgets/Docking/SDockTab.h"
#include "IMediaAssetsModule.h"
#include "MagewellMediaSource.h"
#include "MediaPlate.h"
#include "MediaPlateComponent.h"
#include "MediaPlayer.h"
#include "MediaTexture.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "UObject/StrongObjectPtr.h"

namespace MagewellPlateTest
{
class FCheck final : public IAutomationLatentCommand
{
    static constexpr int32 Width = 960, Height = 540;
    FAutomationTestBase& Test;
    TWeakObjectPtr<AMediaPlate> Plate;
    TStrongObjectPtr<UMagewellMediaSource> Source;
    TWeakObjectPtr<USceneCaptureComponent2D> Camera;
    TSharedPtr<SDockTab> Monitor;
    int32 Step = 0;
    int32 LastMarker = -1;
    double Deadline = 0, ChangeTime = 0;
    FTimespan PausedTime = FTimespan::Zero();
    bool bDirtyBefore = false;
    bool bStepped = false;
    const FText RealtimeReason = FText::FromString(TEXT("Magewell isolated plate test"));

    void AdvanceOffscreenPlate(double Now)
    {
        // In an offscreen editor there may be no viewport ticking the editor world.
        // The stock plate applies its pending transport command in TickComponent.
        if (bStepped || Now - ChangeTime < 1.0) return;
        bStepped = true;
        Test.AddInfo(TEXT("Advancing one Media Plate component tick in the offscreen world"));
        UActorComponent* Component = Plate->MediaPlateComponent.Get();
        Component->TickComponent(1.0f/60.0f, LEVELTICK_ViewportsOnly, &Component->PrimaryComponentTick);
    }

    // Exercise the receive side of the stock Media Plate Multi-User handler locally.
    // The remote flag prevents nDisplay from forwarding this event.
    void Dispatch(EMediaPlateEventState Action)
    {
        ChangeTime = FPlatformTime::Seconds();
        bStepped = false;
        FModuleManager::GetModuleChecked<IMediaAssetsModule>("MediaAssets").BroadcastOnMediaStateChangedEvent(
            {Plate->GetPathName()}, static_cast<uint8>(Action), true);
    }

    bool Setup(UWorld* World)
    {
        FActorSpawnParameters Params;
        Params.ObjectFlags = RF_Transient;
        Plate = World->SpawnActor<AMediaPlate>(FVector::ZeroVector, FRotator::ZeroRotator, Params);
        if (!Plate.IsValid()) return false;
        UClass* FactoryType = FindObject<UClass>(nullptr, TEXT("/Script/MagewellDirectEditor.MagewellMediaSourceFactory"));
        if (!FactoryType) { Test.AddError(TEXT("Media source factory is not registered")); return false; }
        UFactory* Factory = NewObject<UFactory>(GetTransientPackage(), FactoryType);
        Test.TestTrue(TEXT("New asset menu enabled"), Factory->ShouldShowInNewMenu());
        Source.Reset(Cast<UMagewellMediaSource>(Factory->FactoryCreateNew(UMagewellMediaSource::StaticClass(),
            GetTransientPackage(), NAME_None, RF_Transient, nullptr, GWarn)));
        if (!Source.IsValid()) return false;
        Test.TestEqual(TEXT("Legacy default"), Source->GetUrl(), FString(TEXT("magewell://sdi")));
        Source->bDetectOnOpen = true;
        Source->DeviceSerial = TEXT(" MW-LAB1 ");
        Test.TestEqual(TEXT("Auto selection"), Source->GetUrl(), FString(TEXT("magewell://sdi?auto=1&serial=MW-LAB1")));
        Source->RequiredNodeId = TEXT("OtherRenderNode");
        Test.TestEqual(TEXT("No hardware options on remote nodes"), Source->GetUrl(), FString(TEXT("magewell://bars-node")));
        Source->RequiredNodeId.Reset();
        Source->DeviceSerial = TEXT("A&mode=1");
        Test.TestFalse(TEXT("Reject invalid serial"), Source->Validate());
        Source->DeviceSerial.Reset();
        Source->bDetectOnOpen = false;
        Source->Resolution = EMagewellResolution::Custom;
        Source->CustomWidth = 1359;
        Test.TestFalse(TEXT("Reject odd width"), Source->Validate());
        Test.TestTrue(TEXT("Invalid mode has no URL"), Source->GetUrl().IsEmpty());
        Source->CustomWidth = 1360;
        Source->CustomHeight = 768;
        Source->FrameRate = FFrameRate(24,1);
        Source->bFallbackToColourBars = false;
        Test.TestEqual(TEXT("Custom SDI only"), Source->GetUrl(), FString(TEXT("magewell://sdi-only?mode=1360x768@24/1")));
        Source->Resolution = EMagewellResolution::FullHD;
        Source->FrameRate = FFrameRate(24000,1001);
        Source->bFallbackToColourBars = true;
        Source->RequiredNodeId = TEXT("OtherRenderNode");
        Test.TestEqual(TEXT("Wrong node does not open hardware"), Source->GetUrl(), FString(TEXT("magewell://bars-node")));
        Source->bFallbackToColourBars = false;
        Test.TestEqual(TEXT("Fallback disabled on wrong node"), Source->GetUrl(), FString(TEXT("magewell://idle")));
        Source->bFallbackToColourBars = true;
        Source->RequiredNodeId.Reset();
        Source->Input = EMagewellMediaInput::ColourBars;

        auto* Component = Plate->MediaPlateComponent.Get();
        Component->SetPlayOnlyWhenVisible(false);
        Component->SetIsAspectRatioAuto(false);
        Component->SelectMediaSourceAsset(Source.Get());
        if (!Component->GetMediaPlayer() || !Component->GetMediaTexture()) return false;
        auto* Cam = NewObject<USceneCaptureComponent2D>(Plate.Get(), NAME_None, RF_Transient);
        auto* RT = NewObject<UTextureRenderTarget2D>(Cam, NAME_None, RF_Transient);
        RT->InitCustomFormat(Width, Height, PF_B8G8R8A8, false);
        RT->UpdateResourceImmediate(true);
        Cam->TextureTarget = RT;
        Cam->ProjectionType = ECameraProjectionMode::Orthographic;
        Cam->OrthoWidth = 2.0f * Plate->StaticMeshComponent->Bounds.BoxExtent.Y;
        Cam->CaptureSource = SCS_SceneColorHDRNoAlpha;
        Cam->bCaptureEveryFrame = false;
        Cam->bCaptureOnMovement = false;
        Cam->PrimitiveRenderMode = ESceneCapturePrimitiveRenderMode::PRM_UseShowOnlyList;
        Cam->ShowOnlyActorComponents(Plate.Get());
        Cam->RegisterComponent();
        Cam->SetWorldLocationAndRotation(FVector(-250,0,0), FRotator::ZeroRotator);
        Camera = Cam;
        FAssetCompilingManager::Get().FinishAllCompilation();
        bDirtyBefore = World->GetPackage()->IsDirty();
        // Match the realtime override normally set by the Media Plate editor Open button.
        for (FEditorViewportClient* Client : GEditor->GetAllViewportClients())
            if (Client && Client->GetWorld() == World) Client->AddRealtimeOverride(true, RealtimeReason);
        Component->Open();
        return true;
    }

    int32 Read(const TCHAR* Label)
    {
        Camera->CaptureScene();
        TArray<FColor> Pixels;
        if (!Camera->TextureTarget->GameThread_GetRenderTargetResource()->ReadPixels(Pixels) ||
            Pixels.Num() != Width * Height)
        {
            Test.AddError(TEXT("Failed to read the Media Plate"));
            return -1;
        }
        for (auto& Pixel : Pixels) Pixel.A = 255;
        TArray64<uint8> PNG;
        FImageUtils::PNGCompressImageArray(Width, Height, Pixels, PNG);
        Test.TestTrue(TEXT("PNG written"), FFileHelper::SaveArrayToFile(PNG,
            *(FPaths::ProjectSavedDir() / FString::Printf(TEXT("MediaPlate-%s.png"), Label))));
        const int32 Expected[] = {7,6,3,2,5,4,1,0};
        for (int32 I=0; I<8; ++I)
        {
            const FColor C = Pixels[Height/2*Width + (2*I+1)*Width/16];
            Test.TestEqual(FString::Printf(TEXT("%s bar %d (%s)"),Label,I,*C.ToString()),
                (C.R>128 ? 4:0) | (C.G>128 ? 2:0) | (C.B>128 ? 1:0), Expected[I]);
        }
        int32 Marker = -1, Count = 0;
        for (int32 X=0; X<Width; ++X)
        {
            const FColor C = Pixels[(Height-20)*Width+X];
            if (C.R>128 && C.G>128 && C.B>128) { Marker = X; ++Count; }
        }
        Test.TestTrue(TEXT("Marker shape"), Count>=2 && Count<=6);
        Test.AddInfo(FString::Printf(TEXT("%s marker %d, player %s"),Label,Marker,
            *Plate->MediaPlateComponent->GetMediaPlayer()->GetPlayerName().ToString()));
        return Marker;
    }

    bool Finish()
    {
        if (Monitor) Monitor->RequestCloseTab();
        for (FEditorViewportClient* Client : GEditor->GetAllViewportClients())
            if (Client) Client->RemoveRealtimeOverride(RealtimeReason, false);
        if (Plate.IsValid())
        {
            Plate->MediaPlateComponent->Close();
            Plate->Destroy();
        }
        return true;
    }

public:
    explicit FCheck(FAutomationTestBase& InTest) : Test(InTest) {}
    bool Update() override
    {
        const double Now = FPlatformTime::Seconds();
        UWorld* World = GEditor->GetEditorWorldContext().World();
        if (Step == 0)
        {
            if (!Setup(World)) { Test.AddError(TEXT("Media Plate setup failed")); return Finish(); }
            Deadline = FPlatformTime::Seconds() + 50;
            ++Step;
            return false;
        }
        if (Now > Deadline || !Plate.IsValid() || !Camera.IsValid())
        {
            Test.AddError(FString::Printf(TEXT("Media Plate test stalled at step %d"), Step));
            return Finish();
        }
        auto* Component = Plate->MediaPlateComponent.Get();
        auto* Player = Component->GetMediaPlayer();
        if (!Player) { Test.AddError(TEXT("Missing plate player")); return Finish(); }
        auto Ready = [&](int32 W, int32 H)
        {
            auto* Texture = Component->GetMediaTexture();
            return Player->IsPlaying() && Player->GetTime() > FTimespan::FromSeconds(0.4) &&
                Texture && Texture->GetWidth()==W && Texture->GetHeight()==H;
        };
        switch (Step)
        {
        case 1:
            if (!Ready(1920,1080)) return false;
            Test.TestTrue(TEXT("Default rate"), FMath::IsNearlyEqual(Player->GetVideoTrackFrameRate(0,0),24000.f/1001.f));
            Test.TestEqual(TEXT("Native player"), Player->GetPlayerName(), FName(TEXT("MagewellDirect")));
            Test.TestEqual(TEXT("Track dimensions"), Player->GetVideoTrackDimensions(0,0), FIntPoint(1920,1080));
            LastMarker = Read(TEXT("Open"));
            ChangeTime = Now;
            break;
        case 2:
            if (Now - ChangeTime < 0.5) return false;
            Test.TestTrue(TEXT("Motion"), LastMarker != Read(TEXT("Moving")));
            Dispatch(EMediaPlateEventState::Pause);
            break;
        case 3:
            if (!Player->IsPaused()) { AdvanceOffscreenPlate(Now); return false; }
            PausedTime = Player->GetTime();
            ChangeTime = Now;
            break;
        case 4:
            if (Now - ChangeTime < 0.3) return false;
            Test.TestTrue(TEXT("Pause held"), PausedTime == Player->GetTime());
            Dispatch(EMediaPlateEventState::Play);
            break;
        case 5:
            if (!Player->IsPlaying()) { AdvanceOffscreenPlate(Now); return false; }
            if (Player->GetTime() <= PausedTime) return false;
            Dispatch(EMediaPlateEventState::Close);
            break;
        case 6:
            if (!Player->IsClosed()) return false;
            Source->Resolution = EMagewellResolution::UHD;
            Source->FrameRate = FFrameRate(60000,1001);
            Test.TestEqual(TEXT("UHD bars URL"), Source->GetUrl(), FString(TEXT("magewell://bars?mode=3840x2160@60000/1001")));
            Dispatch(EMediaPlateEventState::Open);
            break;
        case 7:
            if (!Ready(3840,2160)) return false;
            Test.TestEqual(TEXT("Reopened dimensions"), Player->GetVideoTrackDimensions(0,0), FIntPoint(3840,2160));
            Test.TestTrue(TEXT("Reopened rate"), FMath::IsNearlyEqual(Player->GetVideoTrackFrameRate(0,0),60000.f/1001.f));
            LastMarker = Read(TEXT("UHD"));
            ChangeTime = Now;
            break;
        case 8:
            if (Now - ChangeTime < 0.5) return false;
            Test.TestTrue(TEXT("UHD motion"), LastMarker != Read(TEXT("UHDMoving")));
            Dispatch(EMediaPlateEventState::Close);
            break;
        case 9:
            if (!Player->IsClosed()) return false;
            Source->Resolution = EMagewellResolution::HD;
            Source->FrameRate = FFrameRate(50,1);
            Source->Input = EMagewellMediaInput::SDI;
            Source->bDetectOnOpen = true;
            if (!FParse::Param(FCommandLine::Get(), TEXT("MagewellNoDevice")))
                Source->RequiredNodeId = TEXT("OtherRenderNode");
            Dispatch(EMediaPlateEventState::Open);
            ChangeTime = Now;
            break;
        case 10:
            if (!Ready(1280,720) || Now - ChangeTime < 1.65) return false;
            Test.TestEqual(TEXT("Fallback dimensions"), Player->GetVideoTrackDimensions(0,0), FIntPoint(1280,720));
            Test.TestEqual(TEXT("Fallback rate"), Player->GetVideoTrackFrameRate(0,0),50.f);
            if (FParse::Param(FCommandLine::Get(), TEXT("MagewellNoDevice")))
            {
                const auto Status = UMagewellMediaSource::GetCaptureStatus(Player);
                Test.TestTrue(TEXT("Auto open shows absent device and fallback"),
                    Status.SignalState == EMagewellSignalState::NoDevice && Status.bUsingFallback &&
                    Status.bReopenToMatch && Status.UsbSize == FIntPoint::ZeroValue);
                Test.AddInfo(Status.Summary);
            }
            LastMarker = Read(TEXT("Fallback"));
            Monitor = FGlobalTabmanager::Get()->TryInvokeTab(FTabId(TEXT("MagewellSignalMonitor")));
            Test.TestTrue(TEXT("Signal monitor opened"), Monitor.IsValid());
            ChangeTime = Now;
            break;
        case 11:
            if (Now - ChangeTime < 0.5) return false;
            Test.TestTrue(TEXT("Fallback motion"), LastMarker != Read(TEXT("FallbackMoving")));
            Dispatch(EMediaPlateEventState::Close);
            break;
        case 12:
            if (!Player->IsClosed()) return false;
            Test.TestEqual(TEXT("No level dirty state change during transport"), World->GetPackage()->IsDirty(), bDirtyBefore);
            Test.TestTrue(TEXT("Editor only, no PIE"), !GEditor->PlayWorld);
            return Finish();
        }
        ++Step;
        return false;
    }
};

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMediaPlateTest, "Magewell.Validation.MediaPlate",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMediaPlateTest::RunTest(const FString&)
{
    if (!FParse::Param(FCommandLine::Get(),TEXT("MagewellValidation")) || GEditor->PlayWorld ||
        GEditor->GetEditorWorldContext().World()->GetPackage()->GetName() != TEXT("/Engine/Maps/Entry"))
    {
        AddError(TEXT("Requires isolated HostProject and -MagewellValidation"));
        return false;
    }
    TestEqual(TEXT("D3D12"), FString(GDynamicRHI->GetName()), FString(TEXT("D3D12")));
    TestTrue(TEXT("SM6"), GMaxRHIFeatureLevel == ERHIFeatureLevel::SM6);
    ADD_LATENT_AUTOMATION_COMMAND(FCheck(*this));
    return true;
}
}
