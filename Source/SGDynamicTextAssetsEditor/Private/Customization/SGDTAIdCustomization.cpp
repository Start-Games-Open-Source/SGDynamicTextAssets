// Copyright Start Games, Inc. All Rights Reserved.

#include "Customization/SGDTAIdCustomization.h"

#include "Core/SGDynamicTextAssetId.h"
#include "DetailWidgetRow.h"
#include "HAL/PlatformApplicationMisc.h"
#include "PropertyHandle.h"
#include "SGDTAEditorLogs.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Text/STextBlock.h"
#include "Input/Reply.h"

TSharedRef<IPropertyTypeCustomization> FSGDynamicTextAssetIdCustomization::MakeInstance()
{
	return MakeShareable(new FSGDynamicTextAssetIdCustomization());
}

void FSGDynamicTextAssetIdCustomization::CustomizeHeader(TSharedRef<IPropertyHandle> PropertyHandle,
	FDetailWidgetRow& HeaderRow,
	IPropertyTypeCustomizationUtils& CustomizationUtils)
{
	StructPropertyHandle = PropertyHandle;
	StructPropertyHandle->SetOnPropertyValueChanged(
		FSimpleDelegate::CreateSP(this, &FSGDynamicTextAssetIdCustomization::OnPropertyValueChanged));
	ReadCurrentValue();

	HeaderRow
		.NameContent()
		.HAlign(HAlign_Fill)
		[
			SNew(SHorizontalBox)

			// Property name label
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			[
				PropertyHandle->CreatePropertyNameWidget()
			]

			// Spacer
			+ SHorizontalBox::Slot()
			.FillWidth(1.0f)
			[
				SNew(SSpacer)
			]

			// Copy button (on the name side, before the separator)
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(0.0f, 0.0f, 4.0f, 0.0f)
			[
				SAssignNew(CopyIdButton, SButton)
				.ButtonStyle(FAppStyle::Get(), "SimpleButton")
				.OnClicked(this, &FSGDynamicTextAssetIdCustomization::OnCopyClicked)
				.ToolTipText(INVTEXT("Copy ID to clipboard"))
				.IsEnabled(!bHasMultipleValues)
				.ContentPadding(0.0f)
				[
					SNew(SImage)
					.Image(FAppStyle::GetBrush("GenericCommands.Copy"))
					.ColorAndOpacity(FSlateColor::UseForeground())
				]
			]
		]
		.ValueContent()
		.MinDesiredWidth(300.0f)
		.VAlign(VAlign_Center)
		[
			// Read-only ID text
			SNew(STextBlock)
			.Text(this, &FSGDynamicTextAssetIdCustomization::GetIdDisplayText)
			.Font(IPropertyTypeCustomizationUtils::GetRegularFont())
		];
}

void FSGDynamicTextAssetIdCustomization::CustomizeChildren(TSharedRef<IPropertyHandle> PropertyHandle,
	IDetailChildrenBuilder& ChildBuilder,
	IPropertyTypeCustomizationUtils& CustomizationUtils)
{
	// No children exposed  - the ID is displayed inline in the header row
}

FText FSGDynamicTextAssetIdCustomization::GetIdDisplayText() const
{
	if (!StructPropertyHandle.IsValid())
	{
		return INVTEXT("Invalid");
	}
	if (!StructPropertyHandle->IsValidHandle())
	{
		return INVTEXT("Invalid");
	}

	if (bHasMultipleValues)
	{
		return INVTEXT("Multiple Values");
	}

	TArray<const void*> rawData;
	StructPropertyHandle->AccessRawData(rawData);
	if (rawData.IsEmpty())
	{
		return INVTEXT("None");
	}
	if (rawData[0] == nullptr)
	{
		return INVTEXT("None");
	}

	const FSGDynamicTextAssetId& dataObjectId = *static_cast<const FSGDynamicTextAssetId*>(rawData[0]);
	if (dataObjectId.IsValid())
	{
		return FText::AsCultureInvariant(dataObjectId.ToString());
	}

	return INVTEXT("None");
}

void FSGDynamicTextAssetIdCustomization::ReadCurrentValue()
{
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
	const bool bHasCommonValue = accessResult == FPropertyAccess::Success && valueAddress != nullptr;
	if (!bHasCommonValue)
	{
		TArray<const void*> rawData;
		StructPropertyHandle->AccessRawData(rawData);
		if (rawData.Num() > 1)
		{
			if (rawData[0] == nullptr)
			{
				bHasMultipleValues = true;
			}
			else
			{
				const FSGDynamicTextAssetId* firstValue =
					static_cast<const FSGDynamicTextAssetId*>(rawData[0]);
				for (int32 index = 1; index < rawData.Num(); ++index)
				{
					if (rawData[index] == nullptr)
					{
						bHasMultipleValues = true;
						continue;
					}

					if (*static_cast<const FSGDynamicTextAssetId*>(rawData[index]) != *firstValue)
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
	}
	if (CopyIdButton.IsValid())
	{
		CopyIdButton->SetEnabled(!bHasMultipleValues);
	}
}

void FSGDynamicTextAssetIdCustomization::OnPropertyValueChanged()
{
	ReadCurrentValue();
}

FReply FSGDynamicTextAssetIdCustomization::OnCopyClicked()
{
	if (bHasMultipleValues)
	{
		return FReply::Handled();
	}

	const FText displayText = GetIdDisplayText();
	FPlatformApplicationMisc::ClipboardCopy(*displayText.ToString());
	UE_LOG(LogSGDynamicTextAssetsEditor, Log, TEXT("Copied SGDynamicTextAssetId to clipboard: %s"), *displayText.ToString());
	return FReply::Handled();
}
