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
            "DataValidation",
            "DeveloperToolSettings",
            "Engine",
            "GameplayTags",
            "Json",
            "PropertyEditor",
            "SGDynamicTextAssetsEditor",
            "SGDynamicTextAssetsRuntime",
            "UnrealEd"
        });
    }
}
