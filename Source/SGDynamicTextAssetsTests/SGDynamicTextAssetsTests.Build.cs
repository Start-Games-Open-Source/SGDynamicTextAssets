// Copyright Start Games, Inc. All Rights Reserved.

using UnrealBuildTool;

public class SGDynamicTextAssetsTests : ModuleRules
{
    public SGDynamicTextAssetsTests(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

        PrivateDependencyModuleNames.AddRange(new string[]
        {
            "Core",
            "CoreUObject",
            "DeveloperToolSettings",
            "Engine",
            "Json",
            "PropertyEditor",
            "SGDynamicTextAssetsEditor",
            "SGDynamicTextAssetsRuntime",
            "UnrealEd"
        });
    }
}
