// Copyright Start Games, Inc. All Rights Reserved.

#include "Customization/SGDTASerializerFormatCustomization.h"

#include "DetailWidgetRow.h"
#include "Management/SGDTAFileManager.h"
#include "Serialization/SGDTASerializer.h"
#include "SGDTAEditorLogs.h"
#include "Widgets/Images/SImage.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Input/SSearchBox.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Views/SListView.h"

#define LOCTEXT_NAMESPACE "SGDTASerializerFormatCustomization"

TSharedRef<IPropertyTypeCustomization> FSGDTASerializerFormatCustomization::MakeInstance()
{
	return MakeShareable(new FSGDTASerializerFormatCustomization());
}

void FSGDTASerializerFormatCustomization::CustomizeHeader(TSharedRef<IPropertyHandle> PropertyHandle,
	FDetailWidgetRow& HeaderRow,
	IPropertyTypeCustomizationUtils& CustomizationUtils)
{
	StructPropertyHandle = PropertyHandle;

	// Listen for external changes (reset-to-default, undo, etc.)
	StructPropertyHandle->SetOnPropertyValueChanged(
		FSimpleDelegate::CreateSP(this, &FSGDTASerializerFormatCustomization::OnPropertyValueChanged));

	PopulateFormatEntries();

	// Check for bitmask mode
	const FProperty* property = PropertyHandle->GetProperty();
	bIsBitmaskMode = property && property->HasMetaData(TEXT("SGDTABitmask"));

	if (bIsBitmaskMode)
	{
		BuildBitmaskUI(HeaderRow, PropertyHandle);
		return;
	}

	// Dropdown mode
	ReadCurrentValue();

	HeaderRow
		.NameContent()
		[
			PropertyHandle->CreatePropertyNameWidget()
		]
		.ValueContent()
		.MinDesiredWidth(200.0f)
		.MaxDesiredWidth(400.0f)
		[
			SAssignNew(ComboButton, SComboButton)
			.OnGetMenuContent(FOnGetContent::CreateSP(this, &FSGDTASerializerFormatCustomization::GeneratePickerMenu))
			.ContentPadding(FMargin(4.0f, 2.0f))
			.ButtonContent()
			[
				SNew(SHorizontalBox)

				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(0.0f, 0.0f, 4.0f, 0.0f)
				[
					SAssignNew(DisplayIcon, SImage)
					.Image(GetCurrentIconBrush())
					.DesiredSizeOverride(FVector2D(16.0f, 16.0f))
				]

				+ SHorizontalBox::Slot()
				.FillWidth(1.0f)
				.VAlign(VAlign_Center)
				[
					SAssignNew(DisplayTextBlock, STextBlock)
					.Text(GetCurrentDisplayText())
					.ToolTipText(GetCurrentTooltipText())
				]
			]
		];
}

void FSGDTASerializerFormatCustomization::CustomizeChildren(TSharedRef<IPropertyHandle> PropertyHandle,
	IDetailChildrenBuilder& ChildBuilder,
	IPropertyTypeCustomizationUtils& CustomizationUtils)
{
	// Hide all children - the header handles everything in both modes
}

void FSGDTASerializerFormatCustomization::PopulateFormatEntries()
{
	AllFormatEntries.Reset();

	// Add all registered serializer formats (no "None" entry for bitmask mode,
	// but we add it here and skip it in bitmask mode when building UI)
	TArray<TSharedPtr<ISGDynamicTextAssetSerializer>> serializers =
		FSGDynamicTextAssetFileManager::GetAllRegisteredSerializers();

	// Add "None" entry at the top (used by dropdown mode only)
	TSharedPtr<FSGDTAFormatEntry> noneEntry = MakeShared<FSGDTAFormatEntry>();
	noneEntry->Format = FSGDTASerializerFormat();
	noneEntry->Name = INVTEXT("None");
	noneEntry->Extension = TEXT("");
	noneEntry->IconBrush = nullptr;
	AllFormatEntries.Add(noneEntry);

	for (const TSharedPtr<ISGDynamicTextAssetSerializer>& serializer : serializers)
	{
		if (!serializer.IsValid())
		{
			continue;
		}

		TSharedPtr<FSGDTAFormatEntry> entry = MakeShared<FSGDTAFormatEntry>();
		entry->Format = serializer->GetSerializerFormat();
		entry->Name = serializer->GetFormatName();
		entry->Extension = serializer->GetFileExtension();
#if WITH_EDITOR
		entry->IconBrush = serializer->GetIconBrush();
#endif
		AllFormatEntries.Add(entry);
	}

	FilteredFormatEntries = AllFormatEntries;
}

void FSGDTASerializerFormatCustomization::OnPropertyValueChanged()
{
	if (bIsBitmaskMode)
	{
		ReadCurrentValue();
		ReadBitmaskValues();
		RefreshBitmaskSummary();
	}
	else
	{
		ReadCurrentValue();
		RefreshDisplayWidgets();
	}
}

void FSGDTASerializerFormatCustomization::ReadCurrentValue()
{
	CurrentFormat = FSGDTASerializerFormat();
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
		CurrentFormat = *static_cast<FSGDTASerializerFormat*>(valueAddress);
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
			CurrentFormat = *static_cast<const FSGDTASerializerFormat*>(rawData[0]);
			for (int32 index = 1; index < rawData.Num(); ++index)
			{
				if (rawData[index] == nullptr)
				{
					bHasMultipleValues = true;
					continue;
				}

				if (*static_cast<const FSGDTASerializerFormat*>(rawData[index]) != CurrentFormat)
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

bool FSGDTASerializerFormatCustomization::WriteValue(const FSGDTASerializerFormat& NewFormat)
{
	if (!StructPropertyHandle.IsValid())
	{
		UE_LOG(LogSGDynamicTextAssetsEditor, Warning,
			TEXT("FSGDTASerializerFormatCustomization::WriteValue: StructPropertyHandle is invalid"));
		return false;
	}
	if (!StructPropertyHandle->IsValidHandle())
	{
		UE_LOG(LogSGDynamicTextAssetsEditor, Warning,
			TEXT("FSGDTASerializerFormatCustomization::WriteValue: StructPropertyHandle is not a valid handle"));
		return false;
	}

	const FPropertyAccess::Result writeResult =
		StructPropertyHandle->SetValueFromFormattedString(NewFormat.ToString());
	if (writeResult != FPropertyAccess::Success)
	{
		UE_LOG(LogSGDynamicTextAssetsEditor, Warning,
			TEXT("FSGDTASerializerFormatCustomization::WriteValue: SetValueFromFormattedString failed with result(%d)"),
			static_cast<int32>(writeResult));
		return false;
	}

	CurrentFormat = NewFormat;
	bHasMultipleValues = false;

	RefreshDisplayWidgets();
	return true;
}

void FSGDTASerializerFormatCustomization::RefreshDisplayWidgets()
{
	if (DisplayTextBlock.IsValid())
	{
		DisplayTextBlock->SetText(GetCurrentDisplayText());
		DisplayTextBlock->SetToolTipText(GetCurrentTooltipText());
	}
	if (DisplayIcon.IsValid())
	{
		DisplayIcon->SetImage(GetCurrentIconBrush());
	}
}

FText FSGDTASerializerFormatCustomization::GetCurrentDisplayText() const
{
	if (bHasMultipleValues)
	{
		return INVTEXT("Multiple Values");
	}

	if (!CurrentFormat.IsValid())
	{
		return INVTEXT("None");
	}

	FText formatName = CurrentFormat.GetFormatName();
	FString extension = CurrentFormat.GetFileExtension();

	if (!extension.IsEmpty())
	{
		return FText::Format(INVTEXT("{0} ({1})"), formatName, FText::FromString(extension));
	}

	return formatName;
}

FText FSGDTASerializerFormatCustomization::GetCurrentTooltipText() const
{
	if (bHasMultipleValues)
	{
		return INVTEXT("The selected objects have different serializer formats.");
	}

	if (!CurrentFormat.IsValid())
	{
		return INVTEXT("No serializer format selected");
	}

	FText formatName = CurrentFormat.GetFormatName();
	FString extension = CurrentFormat.GetFileExtension();
	FText description = CurrentFormat.GetFormatDescription();

	return FText::Format(INVTEXT("{0}\nExtension: {1}\nType ID: {2}\n{3}"),
		formatName,
		FText::FromString(extension),
		FText::FromString(CurrentFormat.ToString()),
		description);
}

const FSlateBrush* FSGDTASerializerFormatCustomization::GetCurrentIconBrush() const
{
	if (bHasMultipleValues)
	{
		return nullptr;
	}

	if (!CurrentFormat.IsValid())
	{
		return nullptr;
	}

	for (const TSharedPtr<FSGDTAFormatEntry>& entry : AllFormatEntries)
	{
		if (entry->Format == CurrentFormat)
		{
			return entry->IconBrush;
		}
	}

	return nullptr;
}

TSharedRef<SWidget> FSGDTASerializerFormatCustomization::GeneratePickerMenu()
{
	FilteredFormatEntries = AllFormatEntries;

	TSharedRef<SVerticalBox> menuContent = SNew(SVerticalBox);

	if (AllFormatEntries.Num() >= 10)
	{
		menuContent->AddSlot()
			.AutoHeight()
			.Padding(4.0f)
			[
				SNew(SSearchBox)
				.OnTextChanged(this, &FSGDTASerializerFormatCustomization::OnSearchTextChanged)
			];
	}

	menuContent->AddSlot()
		.FillHeight(1.0f)
		.MaxHeight(300.0f)
		[
			SNew(SBox)
			.MinDesiredWidth(250.0f)
			[
				SAssignNew(FormatListView, SListView<TSharedPtr<FSGDTAFormatEntry>>)
				.ListItemsSource(&FilteredFormatEntries)
				.OnGenerateRow(this, &FSGDTASerializerFormatCustomization::GenerateListRow)
				.OnSelectionChanged(this, &FSGDTASerializerFormatCustomization::OnListSelectionChanged)
				.SelectionMode(ESelectionMode::Single)
			]
		];

	return menuContent;
}

TSharedRef<ITableRow> FSGDTASerializerFormatCustomization::GenerateListRow(
	TSharedPtr<FSGDTAFormatEntry> Entry,
	const TSharedRef<STableViewBase>& OwnerTable)
{
	bool bIsSelected = false;
	if (!bHasMultipleValues)
	{
		if (Entry.IsValid())
		{
			bIsSelected = Entry->Format == CurrentFormat;
		}
	}

	return SNew(STableRow<TSharedPtr<FSGDTAFormatEntry>>, OwnerTable)
		.Padding(FMargin(4.0f, 2.0f))
		[
			SNew(SHorizontalBox)

			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(0.0f, 0.0f, 6.0f, 0.0f)
			[
				SNew(SImage)
				.Image(Entry->IconBrush)
				.DesiredSizeOverride(FVector2D(16.0f, 16.0f))
				.Visibility(Entry->IconBrush ? EVisibility::Visible : EVisibility::Collapsed)
			]

			+ SHorizontalBox::Slot()
			.FillWidth(1.0f)
			.VAlign(VAlign_Center)
			[
				SNew(STextBlock)
				.Text(Entry->Name)
				.Font(bIsSelected
					? FAppStyle::GetFontStyle("BoldFont")
					: FAppStyle::GetFontStyle("NormalFont"))
			]

			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(8.0f, 0.0f, 0.0f, 0.0f)
			[
				SNew(STextBlock)
				.Text(FText::FromString(Entry->Extension))
				.ColorAndOpacity(FSlateColor::UseSubduedForeground())
				.Visibility(Entry->Extension.IsEmpty() ? EVisibility::Collapsed : EVisibility::Visible)
			]
		];
}

void FSGDTASerializerFormatCustomization::OnListSelectionChanged(
	TSharedPtr<FSGDTAFormatEntry> SelectedEntry, ESelectInfo::Type SelectInfo)
{
	if (!SelectedEntry.IsValid())
	{
		return;
	}
	if (SelectInfo == ESelectInfo::Direct)
	{
		return;
	}

	if (!WriteValue(SelectedEntry->Format))
	{
		return;
	}

	if (ComboButton.IsValid())
	{
		ComboButton->SetIsOpen(false);
	}
}

void FSGDTASerializerFormatCustomization::OnSearchTextChanged(const FText& SearchText)
{
	const FString searchString = SearchText.ToString();

	if (searchString.IsEmpty())
	{
		FilteredFormatEntries = AllFormatEntries;
	}
	else
	{
		FilteredFormatEntries.Reset();
		for (const TSharedPtr<FSGDTAFormatEntry>& entry : AllFormatEntries)
		{
			if (entry->Name.ToString().Contains(searchString))
			{
				FilteredFormatEntries.Add(entry);
				continue;
			}
			if (entry->Extension.Contains(searchString))
			{
				FilteredFormatEntries.Add(entry);
			}
		}
	}

	if (FormatListView.IsValid())
	{
		FormatListView->RequestListRefresh();
	}
}

void FSGDTASerializerFormatCustomization::BuildBitmaskUI(
	FDetailWidgetRow& HeaderRow, TSharedRef<IPropertyHandle> PropertyHandle)
{
	ReadCurrentValue();
	ReadBitmaskValues();

	HeaderRow
		.NameContent()
		[
			PropertyHandle->CreatePropertyNameWidget()
		]
		.ValueContent()
		.MinDesiredWidth(200.0f)
		.MaxDesiredWidth(400.0f)
		[
			SAssignNew(ComboButton, SComboButton)
			.OnGetMenuContent(FOnGetContent::CreateSP(this, &FSGDTASerializerFormatCustomization::GenerateBitmaskMenu))
			.ContentPadding(FMargin(4.0f, 2.0f))
			.ButtonContent()
			[
				SAssignNew(BitmaskSummaryText, STextBlock)
				.Text(GetBitmaskSummaryText())
				.ToolTipText(INVTEXT("Serializer formats included in this selection"))
			]
		];
}

TSharedRef<SWidget> FSGDTASerializerFormatCustomization::GenerateBitmaskMenu()
{
	// Don't close after selection - allow toggling multiple flags
	FMenuBuilder MenuBuilder(false, nullptr, nullptr, true);

	// Select All / Clear All as standard menu entries
	MenuBuilder.AddMenuEntry(
		INVTEXT("Select All"),
		INVTEXT("Check all serializer formats"),
		FSlateIcon(),
		FUIAction(FExecuteAction::CreateSP(this, &FSGDTASerializerFormatCustomization::OnSelectAllAction)),
		NAME_None,
		EUserInterfaceActionType::Button);

	MenuBuilder.AddMenuEntry(
		INVTEXT("Clear All"),
		INVTEXT("Uncheck all serializer formats"),
		FSlateIcon(),
		FUIAction(FExecuteAction::CreateSP(this, &FSGDTASerializerFormatCustomization::OnClearAllAction)),
		NAME_None,
		EUserInterfaceActionType::Button);

	MenuBuilder.AddSeparator();

	// Format entries with checkmark toggle (skip index 0 which is the "None" entry)
	for (int32 idx = 1; idx < AllFormatEntries.Num(); ++idx)
	{
		const TSharedPtr<FSGDTAFormatEntry>& entry = AllFormatEntries[idx];
		const int32 entryIndex = idx;

		// Display label includes extension in parentheses
		FText displayLabel = entry->Extension.IsEmpty()
			? entry->Name
			: FText::Format(INVTEXT("{0} ({1})"), entry->Name, FText::FromString(entry->Extension));

		MenuBuilder.AddMenuEntry(
			displayLabel,
			FText(),
			FSlateIcon(),
			FUIAction(
				FExecuteAction::CreateSP(this, &FSGDTASerializerFormatCustomization::OnToggleBitmaskEntry, entryIndex),
				FCanExecuteAction(),
				FIsActionChecked::CreateSP(this, &FSGDTASerializerFormatCustomization::IsBitmaskEntryChecked, entryIndex)
			),
			NAME_None,
			EUserInterfaceActionType::Check);
	}

	return MenuBuilder.MakeWidget();
}

void FSGDTASerializerFormatCustomization::ReadBitmaskValues()
{
	if (!StructPropertyHandle.IsValid())
	{
		return;
	}
	if (!StructPropertyHandle->IsValidHandle())
	{
		return;
	}

	// Reset all check states
	for (TSharedPtr<FSGDTAFormatEntry>& entry : AllFormatEntries)
	{
		entry->bIsChecked = false;
	}

	TArray<void*> rawData;
	StructPropertyHandle->AccessRawData(rawData);

	if (rawData.IsEmpty())
	{
		return;
	}

	for (TSharedPtr<FSGDTAFormatEntry>& entry : AllFormatEntries)
	{
		if (!entry->Format.IsValid())
		{
			continue;
		}

		const uint32 formatBit = (1u << entry->Format.GetTypeId());
		bool bIsCheckedForAll = true;
		for (const void* rawValue : rawData)
		{
			if (rawValue == nullptr)
			{
				bIsCheckedForAll = false;
				continue;
			}

			const FSGDTASerializerFormat* format = static_cast<const FSGDTASerializerFormat*>(rawValue);
			if ((format->GetTypeId() & formatBit) == 0)
			{
				bIsCheckedForAll = false;
			}
		}
		entry->bIsChecked = bIsCheckedForAll;
	}
}

void FSGDTASerializerFormatCustomization::WriteBitmaskValues()
{
	if (!StructPropertyHandle.IsValid())
	{
		return;
	}

	// Build bitmask from checked entries
	uint32 bitmask = 0;
	for (const TSharedPtr<FSGDTAFormatEntry>& entry : AllFormatEntries)
	{
		if (entry->bIsChecked && entry->Format.IsValid())
		{
			bitmask |= (1u << entry->Format.GetTypeId());
		}
	}

	if (!WriteValue(FSGDTASerializerFormat(bitmask)))
	{
		ReadCurrentValue();
		ReadBitmaskValues();
		RefreshBitmaskSummary();
		return;
	}
	RefreshBitmaskSummary();
}

void FSGDTASerializerFormatCustomization::OnToggleBitmaskEntry(int32 Index)
{
	if (Index < 0)
	{
		return;
	}
	if (Index >= AllFormatEntries.Num())
	{
		return;
	}

	if (!StructPropertyHandle.IsValid())
	{
		return;
	}
	if (!StructPropertyHandle->IsValidHandle())
	{
		return;
	}

	const uint32 formatBit = 1u << AllFormatEntries[Index]->Format.GetTypeId();
	TArray<void*> rawData;
	StructPropertyHandle->AccessRawData(rawData);
	if (rawData.IsEmpty())
	{
		return;
	}

	bool bIsCheckedForAll = true;
	for (const void* rawValue : rawData)
	{
		if (rawValue == nullptr)
		{
			bIsCheckedForAll = false;
			continue;
		}

		const FSGDTASerializerFormat* format = static_cast<const FSGDTASerializerFormat*>(rawValue);
		if ((format->GetTypeId() & formatBit) == 0)
		{
			bIsCheckedForAll = false;
		}
	}

	StructPropertyHandle->NotifyPreChange();
	for (void* rawValue : rawData)
	{
		if (rawValue == nullptr)
		{
			continue;
		}

		FSGDTASerializerFormat* format = static_cast<FSGDTASerializerFormat*>(rawValue);
		uint32 bitmask = format->GetTypeId();
		if (bIsCheckedForAll)
		{
			bitmask &= ~formatBit;
		}
		else
		{
			bitmask |= formatBit;
		}
		*format = FSGDTASerializerFormat(bitmask);
	}
	StructPropertyHandle->NotifyPostChange(EPropertyChangeType::ValueSet);

	ReadCurrentValue();
	ReadBitmaskValues();
	RefreshBitmaskSummary();
}

bool FSGDTASerializerFormatCustomization::IsBitmaskEntryChecked(int32 Index) const
{
	if (Index >= 0 && Index < AllFormatEntries.Num())
	{
		return AllFormatEntries[Index]->bIsChecked;
	}
	return false;
}

void FSGDTASerializerFormatCustomization::OnSelectAllAction()
{
	// Skip index 0 (None entry)
	for (int32 idx = 1; idx < AllFormatEntries.Num(); ++idx)
	{
		AllFormatEntries[idx]->bIsChecked = true;
	}
	WriteBitmaskValues();
}

void FSGDTASerializerFormatCustomization::OnClearAllAction()
{
	for (TSharedPtr<FSGDTAFormatEntry>& entry : AllFormatEntries)
	{
		entry->bIsChecked = false;
	}
	WriteBitmaskValues();
}

FText FSGDTASerializerFormatCustomization::GetBitmaskSummaryText() const
{
	if (bHasMultipleValues)
	{
		return INVTEXT("Multiple Values");
	}

	int32 checkedCount = 0;
	int32 totalFormats = 0;
	TArray<FString> checkedNames;

	// Skip index 0 (None entry) for counting
	for (int32 idx = 1; idx < AllFormatEntries.Num(); ++idx)
	{
		++totalFormats;
		if (AllFormatEntries[idx]->bIsChecked)
		{
			++checkedCount;
			checkedNames.Add(AllFormatEntries[idx]->Name.ToString());
		}
	}

	if (checkedCount == 0)
	{
		return INVTEXT("None");
	}

	if (checkedCount == totalFormats)
	{
		return INVTEXT("All");
	}

	return FText::FromString(FString::Join(checkedNames, TEXT(" | ")));
}

void FSGDTASerializerFormatCustomization::RefreshBitmaskSummary()
{
	if (BitmaskSummaryText.IsValid())
	{
		BitmaskSummaryText->SetText(GetBitmaskSummaryText());
	}
}

#undef LOCTEXT_NAMESPACE
