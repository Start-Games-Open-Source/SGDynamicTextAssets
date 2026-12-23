// Copyright Start Games, Inc. All Rights Reserved.

using UnrealBuildTool;

public class SGDynamicTextAssetsEditor : ModuleRules
{
    public SGDynamicTextAssetsEditor(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

        PublicDependencyModuleNames.AddRange(new string[]
        {
            "Core",
            "CoreUObject",
            "Engine",
            "PropertyEditor",
            "Slate",
            "UnrealEd",
            "SGDynamicTextAssetsRuntime"
        });

        PrivateDependencyModuleNames.AddRange(new string[]
        {
            "ApplicationCore",
            "DeveloperSettings",
            "SlateCore",
            "EditorStyle",
            "EditorSubsystem",
            "AssetRegistry",
            "DataValidation",
            "AssetTools",
            "SourceControl",
            "SourceControlWindows",
            "InputCore",
            "ToolMenus",
            "Json",
            "JsonUtilities",
            "LevelEditor",
            "WorkspaceMenuStructure",
            "ToolWidgets",
            "ClassViewer",
            "MainFrame"
        });
    }
}
