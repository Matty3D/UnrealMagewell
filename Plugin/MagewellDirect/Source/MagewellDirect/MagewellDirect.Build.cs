using UnrealBuildTool;
public class MagewellDirect : ModuleRules
{
    public MagewellDirect(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        PublicDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine", "MediaAssets", "Media" });
        PrivateDependencyModuleNames.AddRange(new[] { "RHI", "RenderCore", "MediaUtils" });
        PublicSystemLibraries.AddRange(new[] { "ole32.lib", "oleaut32.lib", "strmiids.lib", "uuid.lib", "user32.lib", "hid.lib", "cfgmgr32.lib" });
    }
}
