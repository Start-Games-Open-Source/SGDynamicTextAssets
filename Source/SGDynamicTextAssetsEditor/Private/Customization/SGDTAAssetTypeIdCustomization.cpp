// Copyright Start Games, Inc. All Rights Reserved.

#include "Customization/SGDTAAssetTypeIdCustomization.h"

#include "DetailWidgetRow.h"
#include "Framework/Notifications/NotificationManager.h"
#include "HAL/PlatformApplicationMisc.h"
#include "Input/Reply.h"
#include "Management/SGDynamicTextAssetRegistry.h"
#include "PropertyHandle.h"
#include "SGDTAEditorLogs.h"
#include "Widgets/SSGDTAClassPicker.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Notifications/SNotificationList.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "SGDTAAssetTypeIdCustomization"

TSharedRef<IPropertyTypeCustomization> FSGDTAAssetTypeIdCustomization::MakeInstance()
{
	return MakeShareable(new FSGDTAAssetTypeIdCustomization());
}

void FSGDTAAssetTypeIdCustomization::CustomizeHeader(TSharedRef<IPropertyHandle> PropertyHandle,
	FDetailWidgetRow& HeaderRow,
	IPropertyTypeCustomizationUtils& CustomizationUtils)
{
	StructPropertyHandle = PropertyHandle;
	StructPropertyHandle->SetOnPropertyValueChanged(
		FSimpleDelegate::CreateSP(this, &FSGDTAAssetTypeIdCustomization::OnPropertyValueChanged));

	// Read current value to resolve initial class
	ReadCurrentValue();

	// Resolve the initial class from the current type ID
	UClass* initialClass = nullptr;
	if (CurrentTypeId.IsValid() && !bHasMultipleValues)
	{
		if (USGDynamicTextAssetRegistry* registry = USGDynamicTextAssetRegistry::Get())
		{
			initialClass = registry->ResolveClassForTypeId(CurrentTypeId);
		}
	}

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

			// Searchable class picker
			+ SHorizontalBox::Slot()
			.FillWidth(1.0f)
			.VAlign(VAlign_Center)
			[
				SNew(SOverlay)
				.ToolTipText(this, &FSGDTAAssetTypeIdCustomization::GetCurrentTooltipText)

				+ SOverlay::Slot()
				[
					SAssignNew(ClassPicker, SSGDynamicTextAssetClassPicker)
					.InitialClass(initialClass)
					.bShowNoneOption(true)
					.OnClassSelected(this, &FSGDTAAssetTypeIdCustomization::OnClassPicked)
				]

				+ SOverlay::Slot()
				.HAlign(HAlign_Left)
				.VAlign(VAlign_Center)
				.Padding(8.0f, 0.0f, 0.0f, 0.0f)
				[
					SNew(STextBlock)
					.Text(INVTEXT("Multiple Values"))
					.Visibility_Lambda([this]()
					{
						if (bHasMultipleValues)
						{
							return EVisibility::HitTestInvisible;
						}
						return EVisibility::Collapsed;
					})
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
				.ToolTipText(INVTEXT("Copy Asset Type ID to clipboard"))
				.OnClicked(this, &FSGDTAAssetTypeIdCustomization::OnCopyIdClicked)
				.IsEnabled(CurrentTypeId.IsValid())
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
				.ToolTipText(INVTEXT("Paste Asset Type ID from clipboard"))
				.OnClicked(this, &FSGDTAAssetTypeIdCustomization::OnPasteClicked)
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
				.ToolTipText(INVTEXT("Clear type selection"))
				.OnClicked(this, &FSGDTAAssetTypeIdCustomization::OnClearClicked)
				.IsEnabled(CurrentTypeId.IsValid())
				[
					SNew(SImage)
					.Image(FAppStyle::GetBrush("Icons.X"))
					.ColorAndOpacity(FSlateColor::UseForeground())
				]
			]
		];

	RefreshButtonStates();
}

void FSGDTAAssetTypeIdCustomization::CustomizeChildren(TSharedRef<IPropertyHandle> PropertyHandle,
	IDetailChildrenBuilder& ChildBuilder,
	IPropertyTypeCustomizationUtils& CustomizationUtils)
{
	// Hide all children - the header handles everything
}

void FSGDTAAssetTypeIdCustomization::OnClassPicked(UClass* NewClass)
{
	FSGDynamicTextAssetTypeId newTypeId = FSGDynamicTextAssetTypeId::INVALID_TYPE_ID;

	if (NewClass)
	{
		if (USGDynamicTextAssetRegistry* registry = USGDynamicTextAssetRegistry::Get())
		{
			newTypeId = registry->GetTypeIdForClass(NewClass);
		}
	}

	if (!WriteValue(newTypeId))
	{
		OnPropertyValueChanged();
		return;
	}

	UE_LOG(LogSGDynamicTextAssetsEditor, Verbose, TEXT("Asset type customization: picked %s (%s)"),
		NewClass ? *NewClass->GetName() : TEXT("None"),
		*newTypeId.ToString());
}

FText FSGDTAAssetTypeIdCustomization::GetCurrentDisplayText() const
{
	if (bHasMultipleValues)
	{
		return INVTEXT("Multiple Values");
	}

	if (!CurrentTypeId.IsValid())
	{
		return INVTEXT("None");
	}

	if (USGDynamicTextAssetRegistry* registry = USGDynamicTextAssetRegistry::Get())
	{
		if (UClass* resolvedClass = registry->ResolveClassForTypeId(CurrentTypeId))
		{
			return resolvedClass->GetDisplayNameText();
		}
	}

	// Fallback to displaying the raw GUID
	return FText::FromString(CurrentTypeId.ToString());
}

FText FSGDTAAssetTypeIdCustomization::GetCurrentTooltipText() const
{
	if (bHasMultipleValues)
	{
		return INVTEXT("The selected objects have different asset type IDs.");
	}

	if (!CurrentTypeId.IsValid())
	{
		return INVTEXT("No asset type selected");
	}

	FText displayName = INVTEXT("Unknown");
	FString className = TEXT("Unknown");
	if (USGDynamicTextAssetRegistry* registry = USGDynamicTextAssetRegistry::Get())
	{
		if (UClass* resolvedClass = registry->ResolveClassForTypeId(CurrentTypeId))
		{
			displayName = resolvedClass->GetDisplayNameText();
			className = resolvedClass->GetName();
		}
	}

	return FText::Format(INVTEXT("{0}\nClass: {1}\nAsset Type ID: {2}"),
		displayName,
		FText::FromString(className),
		FText::FromString(CurrentTypeId.ToString()));
}

FReply FSGDTAAssetTypeIdCustomization::OnClearClicked()
{
	if (!WriteValue(FSGDynamicTextAssetTypeId::INVALID_TYPE_ID))
	{
		OnPropertyValueChanged();
		return FReply::Handled();
	}

	// Update the picker to show None
	if (ClassPicker.IsValid())
	{
		ClassPicker->SetSelectedClass(nullptr);
	}

	UE_LOG(LogSGDynamicTextAssetsEditor, Verbose, TEXT("Cleared asset type ID"));
	return FReply::Handled();
}

FReply FSGDTAAssetTypeIdCustomization::OnCopyIdClicked()
{
	if (bHasMultipleValues)
	{
		return FReply::Handled();
	}

	if (CurrentTypeId.IsValid())
	{
		FPlatformApplicationMisc::ClipboardCopy(*CurrentTypeId.ToString());
		UE_LOG(LogSGDynamicTextAssetsEditor, Verbose, TEXT("Copied Asset Type ID to clipboard: %s"), *CurrentTypeId.ToString());
	}
	return FReply::Handled();
}

FReply FSGDTAAssetTypeIdCustomization::OnPasteClicked()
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
	FSGDynamicTextAssetTypeId parsedTypeId = FSGDynamicTextAssetTypeId::FromString(clipboardText);
	if (parsedTypeId.IsValid())
	{
		if (!WriteValue(parsedTypeId))
		{
			OnPropertyValueChanged();
			return FReply::Handled();
		}

		// Update the picker to reflect the pasted value
		if (ClassPicker.IsValid())
		{
			UClass* resolvedClass = nullptr;
			if (USGDynamicTextAssetRegistry* registry = USGDynamicTextAssetRegistry::Get())
			{
				resolvedClass = registry->ResolveClassForTypeId(parsedTypeId);
			}
			ClassPicker->SetSelectedClass(resolvedClass);
		}

		if (USGDynamicTextAssetRegistry* registry = USGDynamicTextAssetRegistry::Get())
		{
			if (registry->ResolveClassForTypeId(parsedTypeId))
			{
				UE_LOG(LogSGDynamicTextAssetsEditor, Log, TEXT("Pasted Asset Type ID: %s"), *parsedTypeId.ToString());
				return FReply::Handled();
			}
		}

		// Valid GUID but not found in registry
		{
			const FString message = FString::Printf(TEXT("Pasted Asset Type ID (%s),\nnot found in current registry"), *parsedTypeId.ToString());
			UE_LOG(LogSGDynamicTextAssetsEditor, Warning, TEXT("%s"), *message);
			FNotificationInfo info(FText::FromString(message));
			info.ExpireDuration = 3.0f;
			info.Image = FAppStyle::GetBrush("Icons.WarningWithColor");
			FSlateNotificationManager::Get().AddNotification(info);
		}
		return FReply::Handled();
	}

	{
		const FString message = FString::Printf(TEXT("Paste failed: clipboard content\n'%s' is not a valid Asset Type ID"), *clipboardText);
		UE_LOG(LogSGDynamicTextAssetsEditor, Warning, TEXT("%s"), *message);
		FNotificationInfo info(FText::FromString(message));
		info.ExpireDuration = 3.0f;
		info.Image = FAppStyle::GetBrush("Icons.ErrorWithColor");
		FSlateNotificationManager::Get().AddNotification(info);
	}

	return FReply::Handled();
}

void FSGDTAAssetTypeIdCustomization::ReadCurrentValue()
{
	CurrentTypeId = FSGDynamicTextAssetTypeId::INVALID_TYPE_ID;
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
		CurrentTypeId = *static_cast<FSGDynamicTextAssetTypeId*>(valueAddress);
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
			CurrentTypeId = *static_cast<const FSGDynamicTextAssetTypeId*>(rawData[0]);
			for (int32 index = 1; index < rawData.Num(); ++index)
			{
				if (rawData[index] == nullptr)
				{
					bHasMultipleValues = true;
					continue;
				}

				if (*static_cast<const FSGDynamicTextAssetTypeId*>(rawData[index]) != CurrentTypeId)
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

void FSGDTAAssetTypeIdCustomization::OnPropertyValueChanged()
{
	ReadCurrentValue();

	UClass* selectedClass = nullptr;
	if (CurrentTypeId.IsValid() && !bHasMultipleValues)
	{
		if (USGDynamicTextAssetRegistry* registry = USGDynamicTextAssetRegistry::Get())
		{
			selectedClass = registry->ResolveClassForTypeId(CurrentTypeId);
		}
	}

	if (ClassPicker.IsValid())
	{
		ClassPicker->SetSelectedClass(selectedClass);
	}
}

bool FSGDTAAssetTypeIdCustomization::WriteValue(const FSGDynamicTextAssetTypeId& NewTypeId)
{
	if (!StructPropertyHandle.IsValid())
	{
		UE_LOG(LogSGDynamicTextAssetsEditor, Warning,
			TEXT("FSGDTAAssetTypeIdCustomization::WriteValue: StructPropertyHandle is invalid"));
		return false;
	}
	if (!StructPropertyHandle->IsValidHandle())
	{
		UE_LOG(LogSGDynamicTextAssetsEditor, Warning,
			TEXT("FSGDTAAssetTypeIdCustomization::WriteValue: StructPropertyHandle is not a valid handle"));
		return false;
	}

	const FPropertyAccess::Result writeResult =
		StructPropertyHandle->SetValueFromFormattedString(NewTypeId.ToString());
	if (writeResult != FPropertyAccess::Success)
	{
		UE_LOG(LogSGDynamicTextAssetsEditor, Warning,
			TEXT("FSGDTAAssetTypeIdCustomization::WriteValue: SetValueFromFormattedString failed with result(%d)"),
			static_cast<int32>(writeResult));
		return false;
	}

	CurrentTypeId = NewTypeId;
	bHasMultipleValues = false;

	RefreshButtonStates();
	return true;
}

void FSGDTAAssetTypeIdCustomization::RefreshButtonStates()
{
	const bool bHasValidId = CurrentTypeId.IsValid();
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
