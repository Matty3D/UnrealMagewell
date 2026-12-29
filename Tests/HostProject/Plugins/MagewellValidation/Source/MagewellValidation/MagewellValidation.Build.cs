using UnrealBuildTool;
public class MagewellValidation : ModuleRules
{
    public MagewellValidation(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        PrivateDependencyModuleNames.AddRange(new[] {
            "Core", "CoreUObject", "Engine", "RHI", "RenderCore", "UnrealEd", "MagewellDirect",
            "MediaAssets", "MediaPlate", "Media", "Slate", "SlateCore"
        });
    }
}
