using UnrealBuildTool;
public class MagewellDirectEditor : ModuleRules
{
    public MagewellDirectEditor(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        PrivateDependencyModuleNames.AddRange(new[] {
            "Core", "CoreUObject", "Engine", "UnrealEd", "AssetDefinition", "EditorFramework",
            "AssetTools", "MediaAssets", "MediaPlayerEditor", "MagewellDirect", "Slate", "SlateCore"
        });
    }
}
