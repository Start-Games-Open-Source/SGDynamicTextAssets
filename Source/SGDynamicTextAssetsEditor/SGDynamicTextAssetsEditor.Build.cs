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
            "SGDynamicTextAssetsRuntime"
        });

        PrivateDependencyModuleNames.AddRange(new string[]
        {
            "ApplicationCore",
            "DeveloperSettings",
            "UnrealEd",
            "SlateCore",
            "EditorStyle",
            "EditorSubsystem",
            "AssetRegistry",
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
