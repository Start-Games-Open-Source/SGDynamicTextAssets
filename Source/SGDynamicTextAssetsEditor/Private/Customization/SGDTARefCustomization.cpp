// Copyright Start Games, Inc. All Rights Reserved.

#include "Customization/SGDTARefCustomization.h"

#include "Core/SGDynamicTextAsset.h"
#include "Core/SGDynamicTextAssetRef.h"
#include "Core/SGDynamicTextAssetTypeId.h"
#include "DetailWidgetRow.h"
#include "Editor/SGDTAEditorToolkit.h"
#include "Editor/SSGDynamicTextAssetIcon.h"
#include "HAL/PlatformApplicationMisc.h"
#include "Input/Reply.h"
#include "Management/SGDTAFileManager.h"
#include "Management/SGDynamicTextAssetFileInfo.h"
#include "Management/SGDynamicTextAssetRegistry.h"
#include "PropertyHandle.h"
#include "SGDTAEditorLogs.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Input/SComboBox.h"
#include "Widgets/Input/SSearchBox.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Views/SListView.h"

#define LOCTEXT_NAMESPACE "SGDynamicTextAssetRefCustomization"

TSharedRef<IPropertyTypeCustomization> FSGDynamicTextAssetRefCustomization::MakeInstance()
{
	return MakeShareable(new FSGDynamicTextAssetRefCustomization());
}

void FSGDynamicTextAssetRefCustomization::CustomizeHeader(TSharedRef<IPropertyHandle> PropertyHandle,
	FDetailWidgetRow& HeaderRow,
	IPropertyTypeCustomizationUtils& CustomizationUtils)
{
	StructPropertyHandle = PropertyHandle;

	// Get child handle for the ID field
	IdHandle = StructPropertyHandle->GetChildHandle(GET_MEMBER_NAME_CHECKED(FSGDynamicTextAssetRef, Id));
	if (IdHandle.IsValid())
	{
		IdHandle->SetOnPropertyValueChanged(
			FSimpleDelegate::CreateSP(this, &FSGDynamicTextAssetRefCustomization::OnPropertyValueChanged));
	}

	// Build picker entries first so AllEntries is populated when ReadCurrentValues resolves display name
	RebuildPickerEntries();

	// Read current values (resolves UserFacingId from AllEntries)
	ReadCurrentValues();

	// Build available class names for the editor filter
	AvailableClassNames.Reset();
	AvailableClassNames.Add(MakeShared<FString>(TEXT("All Types")));

	if (USGDynamicTextAssetRegistry* registry = USGDynamicTextAssetRegistry::Get())
	{
		TArray<UClass*> allClasses;
		registry->GetAllInstantiableClasses(allClasses);
		for (UClass* registeredClass : allClasses)
		{
			if (registeredClass)
			{
				AvailableClassNames.Add(MakeShared<FString>(registeredClass->GetName()));
			}
		}
	}

	HeaderRow
		.NameContent()
		[
			PropertyHandle->CreatePropertyNameWidget()
		]
		.ValueContent()
		.MinDesiredWidth(300.0f)
		.MaxDesiredWidth(600.0f)
		[
			SNew(SHorizontalBox)

			// Searchable combo button picker
			+ SHorizontalBox::Slot()
			.FillWidth(1.0f)
			.VAlign(VAlign_Center)
			[
				SAssignNew(ComboButton, SComboButton)
				.OnGetMenuContent(this, &FSGDynamicTextAssetRefCustomization::GeneratePickerMenu)
				.ButtonContent()
				[
					SAssignNew(DisplayTextBlock, STextBlock)
					.Text(GetCurrentDisplayText())
					.ToolTipText(GetCurrentTooltipText())
				]
			]

			// Open Editor button
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(4.0f, 0.0f, 0.0f, 0.0f)
			[
				SAssignNew(OpenEditorButton, SButton)
				.ButtonStyle(FAppStyle::Get(), "SimpleButton")
				.ToolTipText(INVTEXT("Open dynamic text asset in editor"))
				.OnClicked(this, &FSGDynamicTextAssetRefCustomization::OnOpenEditorClicked)
				.IsEnabled(CurrentId.IsValid())
				[
					SNew(SImage)
					.Image(FAppStyle::GetBrush("Icons.Edit"))
					.ColorAndOpacity(FSlateColor::UseForeground())
				]
			]

			// Copy ID button
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(2.0f, 0.0f, 0.0f, 0.0f)
			[
				SAssignNew(CopyIdButton, SButton)
				.ButtonStyle(FAppStyle::Get(), "SimpleButton")
				.ToolTipText(INVTEXT("Copy ID to clipboard"))
				.OnClicked(this, &FSGDynamicTextAssetRefCustomization::OnCopyIdClicked)
				.IsEnabled(CurrentId.IsValid())
				[
					SNew(SImage)
					.Image(FAppStyle::GetBrush("GenericCommands.Copy"))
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
				.ToolTipText(INVTEXT("Clear reference"))
				.OnClicked(this, &FSGDynamicTextAssetRefCustomization::OnClearClicked)
				.IsEnabled(CurrentId.IsValid())
				[
					SNew(SImage)
					.Image(FAppStyle::GetBrush("Icons.X"))
					.ColorAndOpacity(FSlateColor::UseForeground())
				]
			]
		];

	RefreshDisplayState();
}

void FSGDynamicTextAssetRefCustomization::CustomizeChildren(TSharedRef<IPropertyHandle> PropertyHandle,
	IDetailChildrenBuilder& ChildBuilder,
	IPropertyTypeCustomizationUtils& CustomizationUtils)
{
	// Hide all children - the header handles everything
}

TSharedRef<SWidget> FSGDynamicTextAssetRefCustomization::GeneratePickerMenu()
{
	// Re-scan files each time the dropdown opens so newly created/deleted DTAs are reflected
	RebuildPickerEntries();

	return SNew(SBox)
		.MinDesiredWidth(300.0f)
		.MaxDesiredHeight(400.0f)
		[
			SNew(SVerticalBox)

			// Search box
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(4.0f)
			[
				SNew(SSearchBox)
				.HintText(INVTEXT("Search dynamic text assets..."))
				.OnTextChanged(this, &FSGDynamicTextAssetRefCustomization::OnSearchTextChanged)
			]

			// Editor-local class filter
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(4.0f, 0.0f, 4.0f, 4.0f)
			[
				SNew(SHorizontalBox)

				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(0.0f, 0.0f, 4.0f, 0.0f)
				[
					SNew(STextBlock)
					.Text(INVTEXT("Filter:"))
				]

				+ SHorizontalBox::Slot()
				.FillWidth(1.0f)
				[
					SNew(SComboBox<TSharedPtr<FString>>)
					.OptionsSource(&AvailableClassNames)
					.OnSelectionChanged(this, &FSGDynamicTextAssetRefCustomization::OnEditorFilterClassChanged)
					.OnGenerateWidget_Lambda([](TSharedPtr<FString> Item)
					{
						return SNew(STextBlock).Text(FText::FromString(*Item));
					})
					.Content()
					[
						SNew(STextBlock)
						.Text_Lambda([this]()
						{
							return EditorFilterClassName.IsEmpty()
								? INVTEXT("All Types")
								: FText::FromString(EditorFilterClassName);
						})
					]
				]
			]

			// List view
			+ SVerticalBox::Slot()
			.FillHeight(1.0f)
			[
				SAssignNew(PickerListView, SListView<TSharedPtr<FSGDTAPickerEntry>>)
				.ListItemsSource(&FilteredEntries)
				.OnGenerateRow(this, &FSGDynamicTextAssetRefCustomization::GenerateListRow)
				.OnSelectionChanged(this, &FSGDynamicTextAssetRefCustomization::OnListSelectionChanged)
				.SelectionMode(ESelectionMode::Single)
			]
		];
}

FText FSGDynamicTextAssetRefCustomization::FSGDTAPickerEntry::GetDisplayText() const
{
	if (UserFacingId.IsEmpty())
	{
		return FText::FromString(Id.ToString());
	}
	return FText::FromString(FString::Printf(TEXT("%s (%s)"), *UserFacingId, *ClassName));
}

void FSGDynamicTextAssetRefCustomization::RebuildPickerEntries()
{
	AllEntries.Reset();

	// Determine which class to filter by from UPROPERTY metadata
	UClass* metaFilterClass = GetTypeFilterClass();

	// Scan for all dynamic text asset files
	TArray<FString> filePaths;
	FSGDynamicTextAssetFileManager::FindAllDynamicTextAssetFiles(filePaths);

	UE_LOG(LogSGDynamicTextAssetsEditor, Log, TEXT("RebuildPickerEntries: FindAllDynamicTextAssetFiles returned %d file(s)"), filePaths.Num());

	// Build picker entries from file info
	for (const FString& filePath : filePaths)
	{
		FSGDynamicTextAssetFileInfo fileInfo = FSGDynamicTextAssetFileManager::ExtractFileInfoFromFile(filePath);
		if (!fileInfo.bIsValid)
		{
			UE_LOG(LogSGDynamicTextAssetsEditor, Log, TEXT("RebuildPickerEntries: Skipping invalid file info for FilePath(%s)"), *filePath);
			continue;
		}

		// Check class filter from UPROPERTY metadata
		if (metaFilterClass != nullptr && !fileInfo.ClassName.IsEmpty())
		{
			USGDynamicTextAssetRegistry* registry = USGDynamicTextAssetRegistry::Get();
			if (registry)
			{
				TArray<UClass*> allClasses;
				registry->GetAllInstantiableClasses(allClasses);

				UClass* fileClass = nullptr;
				for (UClass* registeredClass : allClasses)
				{
					if (registeredClass && registeredClass->GetName() == fileInfo.ClassName)
					{
						fileClass = registeredClass;
						break;
					}
				}

				if (fileClass && !fileClass->IsChildOf(metaFilterClass))
				{
					continue;
				}
			}
		}

		TSharedPtr<FSGDTAPickerEntry> entry = MakeShared<FSGDTAPickerEntry>();
		entry->Id = fileInfo.Id;
		entry->UserFacingId = fileInfo.UserFacingId;
		entry->ClassName = fileInfo.ClassName;
		entry->FilePath = filePath;
		AllEntries.Add(entry);
	}

	// Sort by UserFacingId
	AllEntries.Sort([](const TSharedPtr<FSGDTAPickerEntry>& A, const TSharedPtr<FSGDTAPickerEntry>& B)
	{
		return A->UserFacingId < B->UserFacingId;
	});

	// Apply current filter
	ApplyFilter();

	UE_LOG(LogSGDynamicTextAssetsEditor, Verbose, TEXT("Rebuilt ref picker with %d entries (%d filtered)"),
		AllEntries.Num(), FilteredEntries.Num());
}

void FSGDynamicTextAssetRefCustomization::ApplyFilter()
{
	FilteredEntries.Reset();

	for (const TSharedPtr<FSGDTAPickerEntry>& entry : AllEntries)
	{
		// Apply editor-local class filter
		if (!EditorFilterClassName.IsEmpty() && EditorFilterClassName != TEXT("All Types"))
		{
			if (entry->ClassName != EditorFilterClassName)
			{
				continue;
			}
		}

		// Apply search text filter
		if (!SearchText.IsEmpty())
		{
			bool bMatchesSearch = entry->UserFacingId.Contains(SearchText, ESearchCase::IgnoreCase);
			if (!bMatchesSearch)
			{
				bMatchesSearch = entry->ClassName.Contains(SearchText, ESearchCase::IgnoreCase);
			}
			if (!bMatchesSearch)
			{
				bMatchesSearch = entry->Id.ToString().Contains(SearchText, ESearchCase::IgnoreCase);
			}

			if (!bMatchesSearch)
			{
				continue;
			}
		}

		FilteredEntries.Add(entry);
	}

	// Refresh the list view if it exists
	if (PickerListView.IsValid())
	{
		PickerListView->RequestListRefresh();
	}
}

FText FSGDynamicTextAssetRefCustomization::GetCurrentDisplayText() const
{
	if (bHasMultipleValues)
	{
		return INVTEXT("Multiple Values");
	}

	if (!CurrentId.IsValid())
	{
		return INVTEXT("[No Dynamic Text Asset Selected]");
	}

	if (!CurrentUserFacingId.IsEmpty())
	{
		return FText::FromString(CurrentUserFacingId);
	}

	return FText::FromString(CurrentId.ToString());
}

FText FSGDynamicTextAssetRefCustomization::GetCurrentTooltipText() const
{
	if (bHasMultipleValues)
	{
		return INVTEXT("The selected objects have different dynamic text asset references.");
	}

	if (!CurrentId.IsValid())
	{
		return INVTEXT("No Dynamic Text Asset selected");
	}

	return FText::Format(INVTEXT("{0}\nID: {1}"),
		FText::FromString(CurrentUserFacingId), FText::FromString(CurrentId.ToString()));
}

void FSGDynamicTextAssetRefCustomization::OnEntrySelected(TSharedPtr<FSGDTAPickerEntry> NewEntry)
{
	if (!NewEntry.IsValid())
	{
		return;
	}

	if (!WriteValues(NewEntry->Id, NewEntry->UserFacingId))
	{
		return;
	}

	// Close the combo button menu
	if (ComboButton.IsValid())
	{
		ComboButton->SetIsOpen(false);
	}

	UE_LOG(LogSGDynamicTextAssetsEditor, Log, TEXT("Selected dynamic text asset ref: %s (%s)"),
		*NewEntry->UserFacingId, *NewEntry->Id.ToString());
}

void FSGDynamicTextAssetRefCustomization::OnListSelectionChanged(TSharedPtr<FSGDTAPickerEntry> NewEntry, ESelectInfo::Type SelectInfo)
{
	if (SelectInfo != ESelectInfo::Direct)
	{
		OnEntrySelected(NewEntry);
	}
}

TSharedRef<ITableRow> FSGDynamicTextAssetRefCustomization::GenerateListRow(TSharedPtr<FSGDTAPickerEntry> Entry,
	const TSharedRef<STableViewBase>& OwnerTable)
{
	return SNew(STableRow<TSharedPtr<FSGDTAPickerEntry>>, OwnerTable)
		[
			SNew(SBox)
			.Padding(FMargin(4.0f, 2.0f))
			[
				SNew(SHorizontalBox)
				.ToolTipText(FText::Format(INVTEXT("{0}\nClass:{1}\nID:{2}"),
					FText::FromString(Entry->UserFacingId),
					FText::FromString(Entry->ClassName),
					FText::FromString(Entry->Id.ToString())))

				// Icon
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(2.0f, 0.0f)
				[
					SNew(SSGDynamicTextAssetIcon)
					.Serializer(FSGDynamicTextAssetFileManager::FindSerializerForFile(Entry->FilePath))
				]

				// Name and class
				+ SHorizontalBox::Slot()
				.FillWidth(1.0f)
				.VAlign(VAlign_Center)
				[
					SNew(SVerticalBox)

					// User facing ID text
					+ SVerticalBox::Slot()
					.AutoHeight()
					[
						SNew(STextBlock)
						.Text(FText::FromString(Entry->UserFacingId))
					]

					// Class text
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(0.0f, 1.0f)
					[
						SNew(STextBlock)
						.Text(FText::FromString(Entry->ClassName))
						.Font(FCoreStyle::GetDefaultFontStyle("Regular", 8))
						.ColorAndOpacity(FSlateColor::UseSubduedForeground())
					]

					// ID text
					+ SVerticalBox::Slot()
					.AutoHeight()
					[
						SNew(STextBlock)
						.Text(FText::FromString(Entry->Id.ToString()))
						.Font(FCoreStyle::GetDefaultFontStyle("Italic", 8))
						.ColorAndOpacity(FSlateColor::UseSubduedForeground())
					]
				]
			]
		];
}

void FSGDynamicTextAssetRefCustomization::OnSearchTextChanged(const FText& NewText)
{
	SearchText = NewText.ToString();
	ApplyFilter();
}

void FSGDynamicTextAssetRefCustomization::OnEditorFilterClassChanged(TSharedPtr<FString> NewClass, ESelectInfo::Type SelectInfo)
{
	if (NewClass.IsValid())
	{
		EditorFilterClassName = *NewClass;
		if (EditorFilterClassName == TEXT("All Types"))
		{
			EditorFilterClassName.Empty();
		}
		ApplyFilter();
	}
}

FReply FSGDynamicTextAssetRefCustomization::OnClearClicked()
{
	FSGDynamicTextAssetId invalidId;
	invalidId.Invalidate();
	if (!WriteValues(invalidId, FString()))
	{
		return FReply::Handled();
	}

	UE_LOG(LogSGDynamicTextAssetsEditor, Log, TEXT("Cleared dynamic text asset ref"));
	return FReply::Handled();
}

FReply FSGDynamicTextAssetRefCustomization::OnCopyIdClicked()
{
	if (bHasMultipleValues)
	{
		return FReply::Handled();
	}

	if (CurrentId.IsValid())
	{
		FPlatformApplicationMisc::ClipboardCopy(*CurrentId.ToString());
		UE_LOG(LogSGDynamicTextAssetsEditor, Log, TEXT("Copied ref ID to clipboard: %s"), *CurrentId.ToString());
	}
	return FReply::Handled();
}

FReply FSGDynamicTextAssetRefCustomization::OnPasteClicked()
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

	// First, try to parse as a GUID
	FSGDynamicTextAssetId parsedId = FSGDynamicTextAssetId::FromString(clipboardText);
	if (parsedId.IsValid())
	{
		// Look up UserFacingId from entries if a matching GUID exists
		FString resolvedUserFacingId;
		for (const TSharedPtr<FSGDTAPickerEntry>& entry : AllEntries)
		{
			if (entry->Id == parsedId)
			{
				resolvedUserFacingId = entry->UserFacingId;
				break;
			}
		}

		if (!WriteValues(parsedId, resolvedUserFacingId))
		{
			return FReply::Handled();
		}
		UE_LOG(LogSGDynamicTextAssetsEditor, Log, TEXT("Pasted GUID ref(%s), UserFacingId(%s)"),
			*parsedId.ToString(), *resolvedUserFacingId);
		return FReply::Handled();
	}

	// Not a valid GUID - try to match as a UserFacingId
	for (const TSharedPtr<FSGDTAPickerEntry>& entry : AllEntries)
	{
		if (entry->UserFacingId == clipboardText)
		{
			if (!WriteValues(entry->Id, entry->UserFacingId))
			{
				return FReply::Handled();
			}
			UE_LOG(LogSGDynamicTextAssetsEditor, Log, TEXT("Pasted UserFacingId ref: %s (%s)"),
				*entry->UserFacingId, *entry->Id.ToString());
			return FReply::Handled();
		}
	}

	// Neither format matched - log a warning
	UE_LOG(LogSGDynamicTextAssetsEditor, Warning, TEXT("Paste failed: clipboard content '%s' is not a valid GUID or known UserFacingId"),
		*clipboardText);

	return FReply::Handled();
}

FReply FSGDynamicTextAssetRefCustomization::OnOpenEditorClicked()
{
	if (bHasMultipleValues)
	{
		return FReply::Handled();
	}

	if (!CurrentId.IsValid())
	{
		return FReply::Handled();
	}

	// Find the entry to get the file path and class
	TSharedPtr<FSGDTAPickerEntry> currentEntry = FindCurrentEntry();
	if (currentEntry.IsValid())
	{
		// Look up the class and type ID from the registry
		UClass* dataObjectClass = nullptr;
		FSGDynamicTextAssetTypeId typeId;
		if (USGDynamicTextAssetRegistry* registry = USGDynamicTextAssetRegistry::Get())
		{
			TArray<UClass*> allClasses;
			registry->GetAllInstantiableClasses(allClasses);
			for (UClass* registeredClass : allClasses)
			{
				if (registeredClass && registeredClass->GetName() == currentEntry->ClassName)
				{
					dataObjectClass = registeredClass;
					break;
				}
			}

			if (dataObjectClass)
			{
				typeId = registry->GetTypeIdForClass(dataObjectClass);
			}
		}

		// Open the dynamic text asset editor
		FSGDynamicTextAssetEditorToolkit::OpenEditor(currentEntry->FilePath, dataObjectClass, typeId);

		UE_LOG(LogSGDynamicTextAssetsEditor, Log, TEXT("Opening dynamic text asset editor for: %s"), *currentEntry->UserFacingId);
	}

	return FReply::Handled();
}

void FSGDynamicTextAssetRefCustomization::ReadCurrentValues()
{
	CurrentId.Invalidate();
	CurrentUserFacingId.Empty();
	bHasMultipleValues = false;

	if (!IdHandle.IsValid())
	{
		return;
	}
	if (!IdHandle->IsValidHandle())
	{
		return;
	}

	void* idValuePtr = nullptr;
	const FPropertyAccess::Result accessResult = IdHandle->GetValueData(idValuePtr);
	if (accessResult == FPropertyAccess::Success && idValuePtr)
	{
		CurrentId = *static_cast<FSGDynamicTextAssetId*>(idValuePtr);
	}
	else
	{
		TArray<const void*> rawData;
		IdHandle->AccessRawData(rawData);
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
				CurrentId = *static_cast<const FSGDynamicTextAssetId*>(rawData[0]);
				for (int32 index = 1; index < rawData.Num(); ++index)
				{
					if (rawData[index] == nullptr)
					{
						bHasMultipleValues = true;
						continue;
					}

					if (*static_cast<const FSGDynamicTextAssetId*>(rawData[index]) != CurrentId)
					{
						bHasMultipleValues = true;
					}
				}
			}
		}
	}
	if (accessResult == FPropertyAccess::MultipleValues)
	{
		bHasMultipleValues = true;
	}

	if (bHasMultipleValues)
	{
		return;
	}

	for (const TSharedPtr<FSGDTAPickerEntry>& entry : AllEntries)
	{
		if (entry->Id == CurrentId)
		{
			CurrentUserFacingId = entry->UserFacingId;
			break;
		}
	}
}

void FSGDynamicTextAssetRefCustomization::OnPropertyValueChanged()
{
	ReadCurrentValues();
	RefreshDisplayState();
}

void FSGDynamicTextAssetRefCustomization::RefreshDisplayState()
{
	// Update display text and tooltip (event-based, not polled)
	if (DisplayTextBlock.IsValid())
	{
		DisplayTextBlock->SetText(GetCurrentDisplayText());
		DisplayTextBlock->SetToolTipText(GetCurrentTooltipText());
	}

	// Update action button enabled states (event-based, not polled)
	const bool bHasValidId = CurrentId.IsValid();
	bool bCanOpen = bHasValidId;
	bool bCanCopy = bHasValidId;
	bool bCanClear = bHasValidId;
	if (bHasMultipleValues)
	{
		bCanOpen = false;
		bCanCopy = false;
		bCanClear = true;
	}
	if (OpenEditorButton.IsValid())
	{
		OpenEditorButton->SetEnabled(bCanOpen);
	}
	if (CopyIdButton.IsValid())
	{
		CopyIdButton->SetEnabled(bCanCopy);
	}
	if (ClearButton.IsValid())
	{
		ClearButton->SetEnabled(bCanClear);
	}
}

bool FSGDynamicTextAssetRefCustomization::WriteValues(
	const FSGDynamicTextAssetId& NewId, const FString& NewUserFacingId)
{
	if (!StructPropertyHandle.IsValid())
	{
		UE_LOG(LogSGDynamicTextAssetsEditor, Warning,
			TEXT("FSGDynamicTextAssetRefCustomization::WriteValues: StructPropertyHandle is invalid"));
		return false;
	}
	if (!StructPropertyHandle->IsValidHandle())
	{
		UE_LOG(LogSGDynamicTextAssetsEditor, Warning,
			TEXT("FSGDynamicTextAssetRefCustomization::WriteValues: StructPropertyHandle is not a valid handle"));
		return false;
	}
	if (!IdHandle.IsValid())
	{
		UE_LOG(LogSGDynamicTextAssetsEditor, Warning,
			TEXT("FSGDynamicTextAssetRefCustomization::WriteValues: IdHandle is invalid"));
		return false;
	}
	if (!IdHandle->IsValidHandle())
	{
		UE_LOG(LogSGDynamicTextAssetsEditor, Warning,
			TEXT("FSGDynamicTextAssetRefCustomization::WriteValues: IdHandle is not a valid handle"));
		return false;
	}

	const FPropertyAccess::Result writeResult = IdHandle->SetValueFromFormattedString(NewId.ToString());
	if (writeResult != FPropertyAccess::Success)
	{
		UE_LOG(LogSGDynamicTextAssetsEditor, Warning,
			TEXT("FSGDynamicTextAssetRefCustomization::WriteValues: SetValueFromFormattedString failed with result(%d)"),
			static_cast<int32>(writeResult));
		return false;
	}

	CurrentId = NewId;
	CurrentUserFacingId = NewUserFacingId;
	bHasMultipleValues = false;

	RefreshDisplayState();
	return true;
}

UClass* FSGDynamicTextAssetRefCustomization::GetTypeFilterClass() const
{
	if (!StructPropertyHandle.IsValid())
	{
		return nullptr;
	}

	// Check for "DynamicTextAssetType" meta tag on the UPROPERTY
	FString typeFilterName;
	if (StructPropertyHandle->GetProperty())
	{
		typeFilterName = StructPropertyHandle->GetProperty()->GetMetaData(TEXT("DynamicTextAssetType"));
	}

	if (typeFilterName.IsEmpty())
	{
		return nullptr;
	}

	// Search registered classes by name
	USGDynamicTextAssetRegistry* registry = USGDynamicTextAssetRegistry::Get();
	if (!registry)
	{
		return nullptr;
	}

	TArray<UClass*> allClasses;
	registry->GetAllInstantiableClasses(allClasses);

	for (UClass* registeredClass : allClasses)
	{
		if (registeredClass && registeredClass->GetName() == typeFilterName)
		{
			return registeredClass;
		}
	}

	return nullptr;
}

TSharedPtr<FSGDynamicTextAssetRefCustomization::FSGDTAPickerEntry> FSGDynamicTextAssetRefCustomization::FindCurrentEntry() const
{
	if (!CurrentId.IsValid())
	{
		return nullptr;
	}

	for (const TSharedPtr<FSGDTAPickerEntry>& entry : AllEntries)
	{
		if (entry->Id == CurrentId)
		{
			return entry;
		}
	}

	return nullptr;
}

#undef LOCTEXT_NAMESPACE
