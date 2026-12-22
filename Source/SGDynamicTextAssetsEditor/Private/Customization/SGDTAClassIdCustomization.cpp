// Copyright Start Games, Inc. All Rights Reserved.

#include "Customization/SGDTAClassIdCustomization.h"

#include "ClassViewerFilter.h"
#include "ClassViewerModule.h"
#include "DetailWidgetRow.h"
#include "Framework/Notifications/NotificationManager.h"
#include "HAL/PlatformApplicationMisc.h"
#include "Input/Reply.h"
#include "Management/SGDTAExtenderManifest.h"
#include "Management/SGDTASerializerExtenderRegistry.h"
#include "Management/SGDynamicTextAssetRegistry.h"
#include "Modules/ModuleManager.h"
#include "PropertyHandle.h"
#include "SGDTAEditorLogs.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Notifications/SNotificationList.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "SGDTAClassIdCustomization"

/**
 * Class viewer filter that restricts displayed classes to subclasses
 * of a given base class. Used by FSGDTAClassIdCustomization to filter
 * the class picker based on the SGDTAClassType meta tag.
 */
class FSGDTAClassIdClassFilter : public IClassViewerFilter
{
public:

	/** The base class that all displayed classes must derive from */
	const UClass* AllowedBaseClass = nullptr;

	virtual bool IsClassAllowed(const FClassViewerInitializationOptions& InInitOptions,
		const UClass* InClass,
		TSharedRef<FClassViewerFilterFuncs> InFilterFuncs) override
	{
		if (!AllowedBaseClass)
		{
			return false;
		}
		if (!InClass)
		{
			return false;
		}
		const bool bIsChildClass = InClass->IsChildOf(AllowedBaseClass);
		if (!bIsChildClass)
		{
			return false;
		}
		return InClass != AllowedBaseClass;
	}

	virtual bool IsUnloadedClassAllowed(const FClassViewerInitializationOptions& InInitOptions,
		const TSharedRef<const IUnloadedBlueprintData> InUnloadedClassData,
		TSharedRef<FClassViewerFilterFuncs> InFilterFuncs) override
	{
		if (!AllowedBaseClass)
		{
			return false;
		}
		return InUnloadedClassData->IsChildOf(AllowedBaseClass);
	}
};

TSharedRef<IPropertyTypeCustomization> FSGDTAClassIdCustomization::MakeInstance()
{
	return MakeShareable(new FSGDTAClassIdCustomization());
}

void FSGDTAClassIdCustomization::CustomizeHeader(TSharedRef<IPropertyHandle> PropertyHandle,
	FDetailWidgetRow& HeaderRow,
	IPropertyTypeCustomizationUtils& CustomizationUtils)
{
	StructPropertyHandle = PropertyHandle;
	StructPropertyHandle->SetOnPropertyValueChanged(
		FSimpleDelegate::CreateSP(this, &FSGDTAClassIdCustomization::OnPropertyValueChanged));

	// Read current value
	ReadCurrentValue();

	// Resolve the base class filter from the SGDTAClassType meta tag
	FilterBaseClass = UObject::StaticClass();
	if (const FProperty* property = PropertyHandle->GetProperty())
	{
		if (property->HasMetaData(TEXT("SGDTAClassType")))
		{
			const FString baseClassName = property->GetMetaData(TEXT("SGDTAClassType"));
			if (!baseClassName.IsEmpty())
			{
				if (UClass* foundClass = FindFirstObject<UClass>(*baseClassName, EFindFirstObjectOptions::NativeFirst))
				{
					FilterBaseClass = foundClass;
				}
				else
				{
					UE_LOG(LogSGDynamicTextAssetsEditor, Warning,
						TEXT("SGDTAClassType meta tag specifies '%s' but the class was not found. Defaulting to UObject."),
						*baseClassName);
				}
			}
		}
	}

	// Set up the class viewer options
	TSharedRef<FSGDTAClassIdClassFilter> classFilter = MakeShared<FSGDTAClassIdClassFilter>();
	classFilter->AllowedBaseClass = FilterBaseClass;

	FClassViewerInitializationOptions classViewerOptions;
	classViewerOptions.Mode = EClassViewerMode::ClassPicker;
	classViewerOptions.DisplayMode = EClassViewerDisplayMode::ListView;
	classViewerOptions.NameTypeToDisplay = EClassViewerNameTypeToDisplay::DisplayName;
	classViewerOptions.bShowNoneOption = true;
	classViewerOptions.bShowUnloadedBlueprints = true;
	classViewerOptions.ClassFilters.Add(classFilter);

	// Create the class viewer widget for use in the combo button menu
	FClassViewerModule& classViewerModule = FModuleManager::LoadModuleChecked<FClassViewerModule>("ClassViewer");
	TSharedRef<SWidget> classViewerWidget = classViewerModule.CreateClassViewer(
		classViewerOptions,
		FOnClassPicked::CreateRaw(this, &FSGDTAClassIdCustomization::OnClassPicked));

	HeaderRow
		.NameContent()
		[
			PropertyHandle->CreatePropertyNameWidget()
		]
		.ValueContent()
		.MinDesiredWidth(250.0f)
		.MaxDesiredWidth(500.0f)
		[
			SNew(SHorizontalBox)

			// Class picker combo button
			+ SHorizontalBox::Slot()
			.FillWidth(1.0f)
			.VAlign(VAlign_Center)
			[
				SAssignNew(ClassPickerCombo, SComboButton)
				.OnGetMenuContent_Lambda([classViewerWidget]()
				{
					return SNew(SBox)
						.MinDesiredWidth(300.0f)
						.MaxDesiredHeight(400.0f)
						[
							classViewerWidget
						];
				})
				.ButtonContent()
				[
					SNew(STextBlock)
					.Text(this, &FSGDTAClassIdCustomization::GetCurrentDisplayText)
					.ToolTipText(this, &FSGDTAClassIdCustomization::GetCurrentTooltipText)
					.Font(IPropertyTypeCustomizationUtils::GetRegularFont())
				]
			]

			// Copy ID button
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(4.0f, 0.0f, 0.0f, 0.0f)
			[
				SAssignNew(CopyIdButton, SButton)
				.ButtonStyle(FAppStyle::Get(), "SimpleButton")
				.ToolTipText(INVTEXT("Copy Class ID to clipboard"))
				.OnClicked(this, &FSGDTAClassIdCustomization::OnCopyIdClicked)
				.IsEnabled(CurrentClassId.IsValid())
				[
					SNew(SImage)
					.Image(FAppStyle::GetBrush("GenericCommands.Copy"))
					.ColorAndOpacity(FSlateColor::UseForeground())
				]
			]

			// Paste ID button
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(2.0f, 0.0f, 0.0f, 0.0f)
			[
				SNew(SButton)
				.ButtonStyle(FAppStyle::Get(), "SimpleButton")
				.ToolTipText(INVTEXT("Paste Class ID from clipboard"))
				.OnClicked(this, &FSGDTAClassIdCustomization::OnPasteClicked)
				[
					SNew(SImage)
					.Image(FAppStyle::GetBrush("GenericCommands.Paste"))
					.ColorAndOpacity(FSlateColor::UseForeground())
				]
			]

			// Clear button
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(2.0f, 0.0f, 0.0f, 0.0f)
			[
				SAssignNew(ClearButton, SButton)
				.ButtonStyle(FAppStyle::Get(), "SimpleButton")
				.ToolTipText(INVTEXT("Clear class ID selection"))
				.OnClicked(this, &FSGDTAClassIdCustomization::OnClearClicked)
				.IsEnabled(CurrentClassId.IsValid())
				[
					SNew(SImage)
					.Image(FAppStyle::GetBrush("Icons.X"))
					.ColorAndOpacity(FSlateColor::UseForeground())
				]
			]
		];

	RefreshButtonStates();
}

void FSGDTAClassIdCustomization::CustomizeChildren(TSharedRef<IPropertyHandle> PropertyHandle,
	IDetailChildrenBuilder& ChildBuilder,
	IPropertyTypeCustomizationUtils& CustomizationUtils)
{
	// Hide all children - the header handles everything
}

void FSGDTAClassIdCustomization::OnClassPicked(UClass* NewClass)
{
	if (NewClass)
	{
		// Resolve UClass -> FSGDTAClassId via the extender registry
		if (const USGDynamicTextAssetRegistry* registry = USGDynamicTextAssetRegistry::Get())
		{
			const FSGDTAClassId resolvedId =
				registry->GetExtenderRegistry().FindExtenderIdByClass(NewClass);

			if (resolvedId.IsValid())
			{
				if (!WriteValue(resolvedId))
				{
					OnPropertyValueChanged();
				}
			}
			else
			{
				UE_LOG(LogSGDynamicTextAssetsEditor, Warning,
					TEXT("Class(%s) is not registered in any extender manifest. Cannot assign ClassId."),
					*NewClass->GetName());
			}
		}
		else
		{
			UE_LOG(LogSGDynamicTextAssetsEditor, Warning,
				TEXT("FSGDTAClassIdCustomization::OnClassPicked: DTA registry is unavailable"));
		}
	}
	else
	{
		if (!WriteValue(FSGDTAClassId::INVALID_CLASS_ID))
		{
			OnPropertyValueChanged();
		}
	}

	if (ClassPickerCombo.IsValid())
	{
		ClassPickerCombo->SetIsOpen(false);
	}
}

FText FSGDTAClassIdCustomization::GetCurrentDisplayText() const
{
	if (bHasMultipleValues)
	{
		return INVTEXT("Multiple Values");
	}

	if (!CurrentClassId.IsValid())
	{
		return INVTEXT("None");
	}

	// Resolve ClassId to UClass via the extender registry, then use its display name
	if (const USGDynamicTextAssetRegistry* registry = USGDynamicTextAssetRegistry::Get())
	{
		for (const FName& key : registry->GetExtenderRegistry().GetAllManifestKeys())
		{
			if (TSharedPtr<FSGDTAExtenderManifest> manifest = registry->GetExtenderRegistry().GetManifest(key))
			{
				if (const FSGDTASerializerExtenderRegistryEntry* entry = manifest->FindByExtenderId(CurrentClassId))
				{
					if (UClass* resolvedClass = entry->Class.Get())
					{
						return resolvedClass->GetDisplayNameText();
					}

					if (!entry->ClassName.IsEmpty())
					{
						return FText::FromString(entry->ClassName);
					}
				}
			}
		}
	}

	// Fallback to GUID string if no manifest entry found
	return FText::FromString(CurrentClassId.ToString());
}

FText FSGDTAClassIdCustomization::GetCurrentTooltipText() const
{
	if (bHasMultipleValues)
	{
		return INVTEXT("The selected objects have different class IDs.");
	}

	if (!CurrentClassId.IsValid())
	{
		return INVTEXT("No class ID selected");
	}

	return FText::Format(INVTEXT("Class ID: {0}"),
		FText::FromString(CurrentClassId.ToString()));
}

FReply FSGDTAClassIdCustomization::OnClearClicked()
{
	if (!WriteValue(FSGDTAClassId::INVALID_CLASS_ID))
	{
		OnPropertyValueChanged();
		return FReply::Handled();
	}

	UE_LOG(LogSGDynamicTextAssetsEditor, Verbose, TEXT("Cleared DTA Class ID"));
	return FReply::Handled();
}

FReply FSGDTAClassIdCustomization::OnCopyIdClicked()
{
	if (bHasMultipleValues)
	{
		return FReply::Handled();
	}

	if (CurrentClassId.IsValid())
	{
		FPlatformApplicationMisc::ClipboardCopy(*CurrentClassId.ToString());
		UE_LOG(LogSGDynamicTextAssetsEditor, Verbose, TEXT("Copied DTA Class ID to clipboard: %s"), *CurrentClassId.ToString());
	}
	return FReply::Handled();
}

FReply FSGDTAClassIdCustomization::OnPasteClicked()
{
	// Read text from system clipboard
	FString clipboardText;
	FPlatformApplicationMisc::ClipboardPaste(clipboardText);
	clipboardText.TrimStartAndEndInline();

	if (clipboardText.IsEmpty())
	{
		UE_LOG(LogSGDynamicTextAssetsEditor, Warning, TEXT("Paste failed: clipboard is empty"));
		return FReply::Handled();
	}

	// Try to parse as a GUID
	FSGDTAClassId parsedClassId = FSGDTAClassId::FromString(clipboardText);
	if (parsedClassId.IsValid())
	{
		if (!WriteValue(parsedClassId))
		{
			OnPropertyValueChanged();
			return FReply::Handled();
		}
		UE_LOG(LogSGDynamicTextAssetsEditor, Log, TEXT("Pasted DTA Class ID: %s"), *parsedClassId.ToString());
		return FReply::Handled();
	}

	{
		const FString message = FString::Printf(TEXT("Paste failed: clipboard content\n'%s' is not a valid Class ID"), *clipboardText);
		UE_LOG(LogSGDynamicTextAssetsEditor, Warning, TEXT("%s"), *message);
		FNotificationInfo info(FText::FromString(message));
		info.ExpireDuration = 5.0f;
		info.Image = FAppStyle::GetBrush("Icons.ErrorWithColor");
		FSlateNotificationManager::Get().AddNotification(info);
	}

	return FReply::Handled();
}

void FSGDTAClassIdCustomization::ReadCurrentValue()
{
	CurrentClassId = FSGDTAClassId::INVALID_CLASS_ID;
	bHasMultipleValues = false;

	if (!StructPropertyHandle.IsValid())
	{
		return;
	}
	if (!StructPropertyHandle->IsValidHandle())
	{
		return;
	}

	void* valueAddress = nullptr;
	const FPropertyAccess::Result accessResult = StructPropertyHandle->GetValueData(valueAddress);
	if (accessResult == FPropertyAccess::Success && valueAddress)
	{
		CurrentClassId = *static_cast<FSGDTAClassId*>(valueAddress);
		RefreshButtonStates();
		return;
	}

	TArray<const void*> rawData;
	StructPropertyHandle->AccessRawData(rawData);
	if (!rawData.IsEmpty())
	{
		if (rawData[0] == nullptr)
		{
			if (rawData.Num() > 1)
			{
				bHasMultipleValues = true;
			}
		}
		else
		{
			CurrentClassId = *static_cast<const FSGDTAClassId*>(rawData[0]);
			for (int32 index = 1; index < rawData.Num(); ++index)
			{
				if (rawData[index] == nullptr)
				{
					bHasMultipleValues = true;
					continue;
				}

				if (*static_cast<const FSGDTAClassId*>(rawData[index]) != CurrentClassId)
				{
					bHasMultipleValues = true;
				}
			}
		}
	}
	if (accessResult == FPropertyAccess::MultipleValues)
	{
		bHasMultipleValues = true;
	}

	RefreshButtonStates();
}

void FSGDTAClassIdCustomization::OnPropertyValueChanged()
{
	ReadCurrentValue();
}

bool FSGDTAClassIdCustomization::WriteValue(const FSGDTAClassId& NewClassId)
{
	if (!StructPropertyHandle.IsValid())
	{
		UE_LOG(LogSGDynamicTextAssetsEditor, Warning,
			TEXT("FSGDTAClassIdCustomization::WriteValue: StructPropertyHandle is invalid"));
		return false;
	}
	if (!StructPropertyHandle->IsValidHandle())
	{
		UE_LOG(LogSGDynamicTextAssetsEditor, Warning,
			TEXT("FSGDTAClassIdCustomization::WriteValue: StructPropertyHandle is not a valid handle"));
		return false;
	}

	const FPropertyAccess::Result writeResult =
		StructPropertyHandle->SetValueFromFormattedString(NewClassId.ToString());
	if (writeResult != FPropertyAccess::Success)
	{
		UE_LOG(LogSGDynamicTextAssetsEditor, Warning,
			TEXT("FSGDTAClassIdCustomization::WriteValue: SetValueFromFormattedString failed with result(%d)"),
			static_cast<int32>(writeResult));
		return false;
	}

	CurrentClassId = NewClassId;
	bHasMultipleValues = false;

	RefreshButtonStates();
	return true;
}

void FSGDTAClassIdCustomization::RefreshButtonStates()
{
	const bool bHasValidId = CurrentClassId.IsValid();
	bool bCanClear = bHasValidId;
	if (bHasMultipleValues)
	{
		bCanClear = true;
	}

	if (CopyIdButton.IsValid())
	{
		bool bCanCopy = bHasValidId;
		if (bHasMultipleValues)
		{
			bCanCopy = false;
		}
		CopyIdButton->SetEnabled(bCanCopy);
	}

	if (ClearButton.IsValid())
	{
		ClearButton->SetEnabled(bCanClear);
	}
}

#undef LOCTEXT_NAMESPACE
