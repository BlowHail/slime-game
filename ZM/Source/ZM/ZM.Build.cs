using UnrealBuildTool;

public class ZM : ModuleRules
{
	public ZM(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"InputCore",
			"EnhancedInput", "Niagara", "RHI", "RenderCore", "ZMShaders",
			"ProceduralMeshComponent", "Slate", "SlateCore"
		});
	}
}

