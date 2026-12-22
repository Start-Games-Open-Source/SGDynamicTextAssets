// Copyright Start Games, Inc. All Rights Reserved.

#include "Editor/SGDTADetailCustomization.h"

#include "Core/SGDynamicTextAsset.h"
#include "DetailCategoryBuilder.h"
#include "DetailLayoutBuilder.h"
#include "DetailWidgetRow.h"
#include "Editor/SSGDTAIdentityBlock.h"
#include "Editor/SGDTAOpenInstanceRegistry.h"
#include "PropertyEditorDelegates.h"
#include "PropertyHandle.h"
#include "Styling/AppStyle.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Text/STextBlock.h"
#include "SGDTAEditorLogs.h"
#include "Statics/SGDynamicTextAssetStatics.h"
#include "UObject/UnrealType.h"

namespace
{
	void AddIdentityValueRow(IDetailCategoryBuilder& Category, const FText& Label, const FText& Tooltip)
	{
		Category.AddCustomRow(Label)
			.NameContent()
			[
				SNew(STextBlock)
				.Text(Label)
				.Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.NormalFont")))
			]
			.ValueContent()
			[
				SNew(STextBlock)
				.Text(INVTEXT("Multiple values"))
				.ToolTipText(Tooltip)
				.Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.NormalFont")))
			];
	}
}

TSharedRef<IDetailCustomization> FSGDTADetailCustomization::MakeInstance()
{
	return MakeShareable(new FSGDTADetailCustomization());
}

FSGDTADetailCustomization::~FSGDTADetailCustomization()
{
	ReleaseProviderDelegates();
}

void FSGDTADetailCustomization::CustomizeDetails(IDetailLayoutBuilder& DetailBuilder)
{
	ReleaseProviderDelegates();
	IdentityBlock.Reset();

	TArray<TWeakObjectPtr<UObject>> objects;
	DetailBuilder.GetObjectsBeingCustomized(objects);

	if (objects.IsEmpty())
	{
		return;
	}

	TWeakObjectPtr<UObject> weakObject = objects[0];
	if (!weakObject.IsValid())
	{
		weakObject.Reset();
	}

	TScriptInterface<ISGDynamicTextAssetProvider> provider;
	if (objects.Num() == 1)
	{
		provider.SetObject(weakObject.Get());
		provider.SetInterface(Cast<ISGDynamicTextAssetProvider>(weakObject.Get()));
		if (!provider.GetObject())
		{
			UE_LOG(LogSGDynamicTextAssetsEditor, Error, TEXT("FSGDTADetailCustomization::CustomizeDetails: Failed to retrieve dynamic text asset from Object(%s)"),
				*GetNameSafe(weakObject.Get()));
			return;
		}

		FProviderDelegateBindings& bindings = ProviderDelegateBindings.AddDefaulted_GetRef();
		bindings.Object = weakObject;
		bindings.IdChangedHandle = provider->GetOnDynamicTextAssetIdChanged().AddSP(
			this, &FSGDTADetailCustomization::RefreshId);
		bindings.UserFacingIdChangedHandle = provider->GetOnUserFacingIdChanged().AddSP(
			this, &FSGDTADetailCustomization::RefreshUserFacingId);
		bindings.VersionChangedHandle = provider->GetOnVersionChanged().AddSP(
			this, &FSGDTADetailCustomization::RefreshVersion);
	}

	IDetailCategoryBuilder& identityCategory = DetailBuilder.EditCategory(
		TEXT("Identity"),
		FText::GetEmpty(),
		ECategoryPriority::Important);

	TSharedPtr<IPropertyHandle> idHandle = DetailBuilder.GetProperty(GET_MEMBER_NAME_CHECKED(USGDynamicTextAsset, DynamicTextAssetId));
	TSharedPtr<IPropertyHandle> userFacingIdHandle = DetailBuilder.GetProperty(GET_MEMBER_NAME_CHECKED(USGDynamicTextAsset, UserFacingId));
	TSharedPtr<IPropertyHandle> versionHandle = DetailBuilder.GetProperty(GET_MEMBER_NAME_CHECKED(USGDynamicTextAsset, Version));

	if (idHandle.IsValid() && idHandle->IsValidHandle())
	{
		DetailBuilder.HideProperty(idHandle);
	}
	if (userFacingIdHandle.IsValid() && userFacingIdHandle->IsValidHandle())
	{
		DetailBuilder.HideProperty(userFacingIdHandle);
	}
	if (versionHandle.IsValid() && versionHandle->IsValidHandle())
	{
		DetailBuilder.HideProperty(versionHandle);
	}

	if (objects.Num() > 1)
	{
		AddIdentityValueRow(identityCategory, INVTEXT("User Facing ID"), INVTEXT("Shown as multiple values for a multi-object selection."));
		AddIdentityValueRow(identityCategory, INVTEXT("Dynamic Text Asset ID"), INVTEXT("Shown as multiple values for a multi-object selection."));
		AddIdentityValueRow(identityCategory, INVTEXT("Version"), INVTEXT("Shown as multiple values for a multi-object selection."));

		FString classTooltip;
		FString pathTooltip;
		for (const TWeakObjectPtr<UObject>& object : objects)
		{
			UObject* selectedObject = object.Get();
			if (!IsValid(selectedObject))
			{
				continue;
			}

			if (!classTooltip.IsEmpty())
			{
				classTooltip.AppendChar(TEXT('\n'));
			}
			classTooltip += selectedObject->GetClass()->GetName();

			if (FSGDTAOpenInstanceRegistry::IsAvailable())
			{
				const TSharedPtr<FSGDTAOpenInstance> instance =
					FSGDTAOpenInstanceRegistry::Get().FindInstanceForObject(selectedObject);
				if (instance.IsValid())
				{
					if (!pathTooltip.IsEmpty())
					{
						pathTooltip.AppendChar(TEXT('\n'));
					}
					pathTooltip += instance->GetPathKey();
				}
			}
		}

		AddIdentityValueRow(identityCategory, INVTEXT("Class"), FText::AsCultureInvariant(classTooltip));
		AddIdentityValueRow(identityCategory, INVTEXT("File Path"),
			pathTooltip.IsEmpty() ? INVTEXT("No open-instance path is available for this selection.")
				: FText::AsCultureInvariant(pathTooltip));
	}
	else
	{
		FText fileFormatVersion = FText::GetEmpty();
		if (TSharedPtr<ISGDynamicTextAssetSerializer> serializer =
			USGDynamicTextAssetStatics::FindSerializerForDynamicTextAssetId(provider->GetDynamicTextAssetId()))
		{
			fileFormatVersion = serializer->GetFileFormatVersion().ToText();
		}

		identityCategory.AddCustomRow(INVTEXT("Identity Properties"))
			.WholeRowContent()
			.HAlign(HAlign_Fill)
			[
				SAssignNew(IdentityBlock, SSGDynamicTextAssetIdentityBlock)
				.DynamicTextAssetId(GetIdText(provider))
				.UserFacingId(GetUserFacingIdText(provider))
				.Version(GetVersionText(provider))
				.FileFormatVersion(fileFormatVersion)
			];
	}

	IDetailCategoryBuilder& fileInfoCategory = DetailBuilder.EditCategory(
		TEXT("File Information"),
		FText::GetEmpty(),
		ECategoryPriority::Important);

	TSharedPtr<IPropertyHandle> extenderHandle =
		DetailBuilder.GetProperty(GET_MEMBER_NAME_CHECKED(USGDynamicTextAsset, AssetBundleExtenderOverride));
	if (extenderHandle.IsValid())
	{
		DetailBuilder.HideProperty(extenderHandle);
		fileInfoCategory.AddProperty(extenderHandle);
	}

	const FName extenderOverrideName = GET_MEMBER_NAME_CHECKED(USGDynamicTextAsset, AssetBundleExtenderOverride);
	UClass* editedClass = objects.Num() == 1 && weakObject.IsValid()
		? weakObject->GetClass()
		: DetailBuilder.GetBaseClass();
	TArray<UObject*> editedObjects;
	for (const TWeakObjectPtr<UObject>& object : objects)
	{
		if (object.IsValid())
		{
			editedObjects.Add(object.Get());
		}
	}

	if (editedClass)
	{
		for (TFieldIterator<FProperty> propIt(editedClass); propIt; ++propIt)
		{
			if (propIt->GetFName() == extenderOverrideName)
			{
				continue;
			}

			const FString category = propIt->GetMetaData(TEXT("Category"));
			if (category.StartsWith(TEXT("SGDTA|File Information")) && !editedObjects.IsEmpty())
			{
				fileInfoCategory.AddExternalObjectProperty(editedObjects, propIt->GetFName());
			}
		}
	}

	DetailBuilder.HideCategory(TEXT("SGDTA"));
}

void FSGDTADetailCustomization::ReleaseProviderDelegates()
{
	for (FProviderDelegateBindings& bindings : ProviderDelegateBindings)
	{
		UObject* object = bindings.Object.Get();
		ISGDynamicTextAssetProvider* provider = Cast<ISGDynamicTextAssetProvider>(object);
		if (!provider)
		{
			continue;
		}

		if (bindings.IdChangedHandle.IsValid())
		{
			provider->GetOnDynamicTextAssetIdChanged().Remove(bindings.IdChangedHandle);
		}
		if (bindings.UserFacingIdChangedHandle.IsValid())
		{
			provider->GetOnUserFacingIdChanged().Remove(bindings.UserFacingIdChangedHandle);
		}
		if (bindings.VersionChangedHandle.IsValid())
		{
			provider->GetOnVersionChanged().Remove(bindings.VersionChangedHandle);
		}
	}

	ProviderDelegateBindings.Reset();
}

TSharedRef<SWidget> FSGDTADetailCustomization::CreateCopyButton(FOnClicked OnCopyClicked, const FText& Tooltip)
{
	return SNew(SButton)
		.ButtonStyle(FAppStyle::Get(), "SimpleButton")
		.OnClicked(OnCopyClicked)
		.ToolTipText(Tooltip)
		.ContentPadding(0.0f)
		[
			SNew(SImage)
			.Image(FAppStyle::GetBrush("GenericCommands.Copy"))
			.ColorAndOpacity(FSlateColor::UseForeground())
		];
}

void FSGDTADetailCustomization::RefreshId(TScriptInterface<ISGDynamicTextAssetProvider> InDynamicTextAsset)
{
	if (!InDynamicTextAsset)
	{
		UE_LOG(LogSGDynamicTextAssetsEditor, Error, TEXT("FSGDTADetailCustomization::RefreshId: Inputted NULL InDynamicTextAsset"));
		return;
	}
	if (!IdentityBlock.IsValid())
	{
		return;
	}
	IdentityBlock->SetIdentityProperties(GetIdText(InDynamicTextAsset), GetUserFacingIdText(InDynamicTextAsset), GetVersionText(InDynamicTextAsset));
}

void FSGDTADetailCustomization::RefreshUserFacingId(TScriptInterface<ISGDynamicTextAssetProvider> InDynamicTextAsset)
{
	if (!InDynamicTextAsset)
	{
		UE_LOG(LogSGDynamicTextAssetsEditor, Error, TEXT("FSGDTADetailCustomization::RefreshId: Inputted NULL InDynamicTextAsset"));
		return;
	}
	if (!IdentityBlock.IsValid())
	{
		return;
	}
	IdentityBlock->SetIdentityProperties(GetIdText(InDynamicTextAsset), GetUserFacingIdText(InDynamicTextAsset), GetVersionText(InDynamicTextAsset));
}

void FSGDTADetailCustomization::RefreshVersion(TScriptInterface<ISGDynamicTextAssetProvider> InDynamicTextAsset)
{
	if (!InDynamicTextAsset)
	{
		UE_LOG(LogSGDynamicTextAssetsEditor, Error, TEXT("FSGDTADetailCustomization::RefreshId: Inputted NULL InDynamicTextAsset"));
		return;
	}
	if (!IdentityBlock.IsValid())
	{
		return;
	}
	IdentityBlock->SetIdentityProperties(GetIdText(InDynamicTextAsset), GetUserFacingIdText(InDynamicTextAsset), GetVersionText(InDynamicTextAsset));
}

FText FSGDTADetailCustomization::GetIdText(const TScriptInterface<ISGDynamicTextAssetProvider>& InDynamicTextAsset) const
{
	return FText::FromString(InDynamicTextAsset->GetDynamicTextAssetId().ToString());
}

FText FSGDTADetailCustomization::GetUserFacingIdText(const TScriptInterface<ISGDynamicTextAssetProvider>& InDynamicTextAsset) const
{
	return FText::FromString(InDynamicTextAsset->GetUserFacingId());
}

FText FSGDTADetailCustomization::GetVersionText(const TScriptInterface<ISGDynamicTextAssetProvider>& InDynamicTextAsset) const
{
	return InDynamicTextAsset->GetVersion().ToText();
}
