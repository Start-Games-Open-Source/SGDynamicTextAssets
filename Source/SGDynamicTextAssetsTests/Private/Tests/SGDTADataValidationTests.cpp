// Copyright Start Games, Inc. All Rights Reserved.

#include "Misc/AutomationTest.h"

#include "Core/SGDynamicTextAssetId.h"
#include "Core/SGDynamicTextAssetTypeId.h"
#include "Core/SGDynamicTextAssetVersion.h"
#include "DataValidationChangelist.h"
#include "Editor.h"
#include "EditorValidatorBase.h"
#include "EditorValidatorSubsystem.h"
#include "HAL/FileManager.h"
#include "Management/SGDTAFileManager.h"
#include "Management/SGDynamicTextAssetRegistry.h"
#include "Misc/DataValidation.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/SGDTASerializer.h"
#include "Tests/SGDTADataValidationTestTypes.h"
#include "Tests/SGDynamicTextAssetUnitTest.h"
#include "Utilities/SGDTAValidationBridge.h"
#include "Utilities/SGDTACookUtils.h"
#include "Editor/SGDTAWritePipeline.h"

namespace SGDTADataValidationTestUtils
{
	struct FTestAssetState
	{
		EDataValidationResult EngineResult = EDataValidationResult::NotValidated;
		EMessageSeverity::Type IssueSeverity = EMessageSeverity::Info;
		FText IssueMessage;
		bool bIsActive = false;
		bool bAddIssue = false;
		TArray<EDataValidationUsecase> Usecases;
	};

	struct FTestValidatorState
	{
		bool bEnabled = false;
		bool bShouldFail = false;
		int32 ValidationCallCount = 0;
	};

	FTestAssetState TEST_ASSET_STATE;
	FTestValidatorState TEST_VALIDATOR_STATE;

	class FScopedTestState final
	{
	public:
		FScopedTestState()
		{
			USGDTATestDataValidationAsset::ResetTestState();
			USGDTATestDataValidationAsset::BeginTestState();
			USGDTATestDataValidationValidator::ResetTestState();
		}

		~FScopedTestState()
		{
			USGDTATestDataValidationAsset::ResetTestState();
			USGDTATestDataValidationValidator::ResetTestState();
		}
	};

	class FScopedTestDirectory final
	{
	public:
		FScopedTestDirectory()
			: Directory(FPaths::Combine(
				FPaths::AutomationTransientDir(),
				TEXT("SGDTADataValidation"),
				FGuid::NewGuid().ToString(EGuidFormats::Digits)))
		{
			IFileManager::Get().MakeDirectory(*Directory, true);
		}

		~FScopedTestDirectory()
		{
			IFileManager::Get().DeleteDirectory(*Directory, false, true);
		}

		const FString& GetDirectory() const
		{
			return Directory;
		}

	private:
		FString Directory;
	};

	USGDTATestDataValidationAsset* MakeValidAsset()
	{
		USGDTATestDataValidationAsset* asset = NewObject<USGDTATestDataValidationAsset>();
		asset->SetDynamicTextAssetId(FSGDynamicTextAssetId::NewGeneratedId());
		asset->SetUserFacingId(TEXT("Data Validation Test Asset"));
		asset->SetVersion(FSGDynamicTextAssetVersion(1, 0, 0));
		return asset;
	}

	bool WriteTestAssetFile(
		FAutomationTestBase& Test,
		const FString& FilePath,
		const FString& UserFacingId)
	{
		const TSharedPtr<ISGDynamicTextAssetSerializer> serializer =
			FSGDynamicTextAssetFileManager::FindSerializerForExtension(TEXT(".dta.json"));
		if (!Test.TestTrue(TEXT("A JSON DTA serializer should be registered"), serializer.IsValid()))
		{
			return false;
		}

		const USGDynamicTextAssetRegistry* registry = USGDynamicTextAssetRegistry::Get();
		if (!Test.TestNotNull(TEXT("The DTA registry should be available"), registry))
		{
			return false;
		}

		const FSGDynamicTextAssetTypeId baseTypeId =
			registry->GetTypeIdForClass(USGDynamicTextAsset::StaticClass());
		if (!Test.TestTrue(TEXT("The base DTA should have a registered type ID"), baseTypeId.IsValid()))
		{
			return false;
		}

		FString contents = serializer->GetDefaultFileContent(
			USGDynamicTextAsset::StaticClass(),
			FSGDynamicTextAssetId::NewGeneratedId(),
			UserFacingId);
		const int32 replacedCount = contents.ReplaceInline(
			*baseTypeId.ToString(),
			*USGDTATestDataValidationAsset::StaticClass()->GetName());
		if (!Test.TestEqual(TEXT("The type ID should be replaced by the test class name"), replacedCount, 1))
		{
			return false;
		}

		return Test.TestTrue(
			TEXT("The test DTA file should be written"),
			FFileHelper::SaveStringToFile(contents, *FilePath));
	}

	FString GetContextIssueText(const FDataValidationContext& Context)
	{
		TArray<FString> messages;
		for (const FDataValidationContext::FIssue& issue : Context.GetIssues())
		{
			const FText message = issue.TokenizedMessage.IsValid()
				? issue.TokenizedMessage->ToText()
				: issue.Message;
			messages.Add(message.ToString());
		}
		return FString::Join(messages, TEXT("\n"));
	}

	int32 CountEntriesContaining(
		const TArray<FSGDynamicTextAssetValidationEntry>& Entries,
		const FString& Text)
	{
		int32 count = 0;
		for (const FSGDynamicTextAssetValidationEntry& entry : Entries)
		{
			if (entry.Message.ToString().Contains(Text))
			{
				++count;
			}
		}
		return count;
	}

	UEditorValidatorBase* FindChangelistValidator(FAutomationTestBase& Test)
	{
		if (!Test.TestNotNull(TEXT("The editor should be available"), GEditor))
		{
			return nullptr;
		}

		UEditorValidatorSubsystem* validatorSubsystem =
			GEditor->GetEditorSubsystem<UEditorValidatorSubsystem>();
		if (!Test.TestNotNull(TEXT("The editor validator subsystem should be available"), validatorSubsystem))
		{
			return nullptr;
		}

		UEditorValidatorBase* changelistValidator = nullptr;
		validatorSubsystem->ForEachEnabledValidator(
			[&changelistValidator](UEditorValidatorBase* validator)
			{
				if (validator->GetClass()->GetFName() == FName(TEXT("SGDynamicTextAssetChangelistValidator")))
				{
					changelistValidator = validator;
				}
				return true;
			});

		Test.TestNotNull(TEXT("The plugin changelist validator should be registered"), changelistValidator);
		return changelistValidator;
	}

	FString MakeProjectRelativePath(const FString& FilePath)
	{
		FString relativePath = FilePath;
		const FString projectDir = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir());
		FPaths::MakePathRelativeTo(relativePath, *projectDir);
		return relativePath;
	}
}

void USGDTATestDataValidationAsset::ConfigureEngineResponse(
	EDataValidationResult Result,
	bool bAddIssue,
	EMessageSeverity::Type IssueSeverity,
	const FText& IssueMessage)
{
	using namespace SGDTADataValidationTestUtils;
	TEST_ASSET_STATE.EngineResult = Result;
	TEST_ASSET_STATE.bAddIssue = bAddIssue;
	TEST_ASSET_STATE.IssueSeverity = IssueSeverity;
	TEST_ASSET_STATE.IssueMessage = IssueMessage;
}

void USGDTATestDataValidationAsset::ResetTestState()
{
	using namespace SGDTADataValidationTestUtils;
	TEST_ASSET_STATE = FTestAssetState();
}

void USGDTATestDataValidationAsset::BeginTestState()
{
	SGDTADataValidationTestUtils::TEST_ASSET_STATE.bIsActive = true;
}

EDataValidationResult USGDTATestDataValidationAsset::IsDataValid(FDataValidationContext& Context) const
{
	using namespace SGDTADataValidationTestUtils;
	const EDataValidationResult superResult = Super::IsDataValid(Context);
	if (!TEST_ASSET_STATE.bIsActive)
	{
		return superResult;
	}

	TEST_ASSET_STATE.Usecases.Add(Context.GetValidationUsecase());

	if (TEST_ASSET_STATE.bAddIssue)
	{
		Context.AddMessage(TEST_ASSET_STATE.IssueSeverity, TEST_ASSET_STATE.IssueMessage);
	}

	return CombineDataValidationResults(superResult, TEST_ASSET_STATE.EngineResult);
}

void USGDTATestDataValidationValidator::Configure(bool bEnabled, bool bShouldFail)
{
	using namespace SGDTADataValidationTestUtils;
	TEST_VALIDATOR_STATE.bEnabled = bEnabled;
	TEST_VALIDATOR_STATE.bShouldFail = bShouldFail;
}

void USGDTATestDataValidationValidator::ResetTestState()
{
	using namespace SGDTADataValidationTestUtils;
	TEST_VALIDATOR_STATE = FTestValidatorState();
}

int32 USGDTATestDataValidationValidator::GetValidationCallCount()
{
	return SGDTADataValidationTestUtils::TEST_VALIDATOR_STATE.ValidationCallCount;
}

bool USGDTATestDataValidationValidator::CanValidateAsset_Implementation(
	const FAssetData&,
	UObject* InObject,
	FDataValidationContext&) const
{
	using namespace SGDTADataValidationTestUtils;
	if (!TEST_VALIDATOR_STATE.bEnabled)
	{
		return false;
	}

	if (InObject == nullptr)
	{
		return false;
	}

	return InObject->GetClass() == USGDTATestDataValidationAsset::StaticClass();
}

EDataValidationResult USGDTATestDataValidationValidator::ValidateLoadedAsset_Implementation(
	const FAssetData&,
	UObject* InAsset,
	FDataValidationContext&)
{
	using namespace SGDTADataValidationTestUtils;
	++TEST_VALIDATOR_STATE.ValidationCallCount;

	if (TEST_VALIDATOR_STATE.bShouldFail)
	{
		AssetFails(InAsset, INVTEXT("Configured test validator failure."));
	}
	else
	{
		AssetPasses(InAsset);
	}

	return GetValidationResult();
}

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDTADataValidation_Bridge_SeverityMappingPreservesOrigin,
	"Plugins.StartGames.SGDynamicTextAssets.Editor.DataValidation.Bridge.SeverityMapping",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDTADataValidation_Bridge_SeverityMappingPreservesOrigin::RunTest(const FString&)
{
	using namespace SGDTADataValidationTestUtils;
	FScopedTestState testState;
	static_cast<void>(testState);
	USGDTATestDataValidationAsset* asset = MakeValidAsset();
	TestNotNull(TEXT("The transient test DTA should be created"), asset);
	if (asset == nullptr)
	{
		return false;
	}

	AddExpectedError(
		TEXT("Skipping project validators because Reason"),
		EAutomationExpectedErrorFlags::Contains,
		6);

	FSGDynamicTextAssetValidationResult result;
	USGDTATestDataValidationAsset::ConfigureEngineResponse(
		EDataValidationResult::Valid, true, EMessageSeverity::Error, INVTEXT("Engine error issue."));
	const bool bErrorPassed = FSGDTAValidationBridge::ValidateWithSubsystemForTesting(
		asset, EDataValidationUsecase::Manual, result, nullptr);
	TestFalse(TEXT("An engine error issue should fail the bridge"), bErrorPassed);
	TestEqual(TEXT("An engine error should create one plugin error"), result.Errors.Num(), 1);
	if (result.Errors.Num() == 1)
	{
		TestEqual(TEXT("The engine error should retain its origin"), result.Errors[0].PropertyPath, TEXT("EngineValidation/IsDataValid"));
		TestEqual(TEXT("The engine error message should be preserved"), result.Errors[0].Message.ToString(), TEXT("Engine error issue."));
	}

	USGDTATestDataValidationAsset::ConfigureEngineResponse(
		EDataValidationResult::Valid, true, EMessageSeverity::Warning, INVTEXT("Engine warning issue."));
	const bool bWarningPassed = FSGDTAValidationBridge::ValidateWithSubsystemForTesting(
		asset, EDataValidationUsecase::Manual, result, nullptr);
	TestTrue(TEXT("An engine warning should not fail the bridge"), bWarningPassed);
	TestEqual(TEXT("A warning should map to one plugin warning"), result.Warnings.Num(), 1);
	if (result.Warnings.Num() == 1)
	{
		TestEqual(TEXT("The warning should retain its origin"), result.Warnings[0].PropertyPath, TEXT("EngineValidation/IsDataValid"));
	}

	USGDTATestDataValidationAsset::ConfigureEngineResponse(
		EDataValidationResult::Valid, true, EMessageSeverity::PerformanceWarning, INVTEXT("Engine performance warning."));
	const bool bPerformanceWarningPassed = FSGDTAValidationBridge::ValidateWithSubsystemForTesting(
		asset, EDataValidationUsecase::Manual, result, nullptr);
	TestTrue(TEXT("A performance warning should not fail the bridge"), bPerformanceWarningPassed);
	TestEqual(TEXT("A performance warning should map to one plugin warning"), result.Warnings.Num(), 1);
	if (result.Warnings.Num() == 1)
	{
		TestEqual(TEXT("The performance warning should retain its origin"), result.Warnings[0].PropertyPath, TEXT("EngineValidation/IsDataValid"));
	}

	USGDTATestDataValidationAsset::ConfigureEngineResponse(
		EDataValidationResult::Valid, true, EMessageSeverity::Info, INVTEXT("Engine info issue."));
	const bool bInfoPassed = FSGDTAValidationBridge::ValidateWithSubsystemForTesting(
		asset, EDataValidationUsecase::Manual, result, nullptr);
	TestTrue(TEXT("An engine info issue should not fail the bridge"), bInfoPassed);
	TestEqual(TEXT("An info issue should map to one plugin info"), result.Infos.Num(), 1);
	if (result.Infos.Num() == 1)
	{
		TestEqual(TEXT("The info should retain its origin"), result.Infos[0].PropertyPath, TEXT("EngineValidation/IsDataValid"));
	}

	USGDTATestDataValidationAsset::ConfigureEngineResponse(
		EDataValidationResult::Invalid, false, EMessageSeverity::Info, FText::GetEmpty());
	const bool bInvalidPassed = FSGDTAValidationBridge::ValidateWithSubsystemForTesting(
		asset, EDataValidationUsecase::Manual, result, nullptr);
	TestFalse(TEXT("Invalid without an issue should fail the bridge"), bInvalidPassed);
	TestEqual(TEXT("Invalid without an issue should synthesize one error"), result.Errors.Num(), 1);
	if (result.Errors.Num() == 1)
	{
		TestEqual(TEXT("The synthesized error should retain its origin"), result.Errors[0].PropertyPath, TEXT("EngineValidation/IsDataValid"));
	}

	USGDTATestDataValidationAsset::ConfigureEngineResponse(
		EDataValidationResult::NotValidated, false, EMessageSeverity::Info, FText::GetEmpty());
	const bool bNotValidatedPassed = FSGDTAValidationBridge::ValidateWithSubsystemForTesting(
		asset, EDataValidationUsecase::Manual, result, nullptr);
	TestTrue(TEXT("NotValidated without issues should pass the bridge"), bNotValidatedPassed);
	TestTrue(TEXT("NotValidated without issues should add nothing"), result.IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDTADataValidation_Bridge_ProjectValidatorBlocksInvalidAssets,
	"Plugins.StartGames.SGDynamicTextAssets.Editor.DataValidation.Bridge.ProjectValidatorBlocks",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDTADataValidation_Bridge_ProjectValidatorBlocksInvalidAssets::RunTest(const FString&)
{
	using namespace SGDTADataValidationTestUtils;
	FScopedTestState testState;
	static_cast<void>(testState);
	USGDTATestDataValidationAsset* asset = MakeValidAsset();
	TestNotNull(TEXT("The transient test DTA should be created"), asset);
	if (asset == nullptr)
	{
		return false;
	}

	USGDTATestDataValidationValidator::Configure(true, true);
	FSGDynamicTextAssetValidationResult failedResult;
	const bool bFailedAssetPassed = FSGDTAValidationBridge::Validate(
		asset, EDataValidationUsecase::Manual, failedResult);
	TestFalse(TEXT("The configured project validator should fail the test DTA"), bFailedAssetPassed);
	TestEqual(
		TEXT("The configured validator failure should be reported once"),
		CountEntriesContaining(failedResult.Errors, TEXT("Configured test validator failure.")),
		1);
	TestTrue(
		TEXT("The native test validator should have been called"),
		USGDTATestDataValidationValidator::GetValidationCallCount() > 0);

	USGDTATestDataValidationValidator::Configure(true, false);
	const int32 validationCallCountBeforePass = USGDTATestDataValidationValidator::GetValidationCallCount();
	FSGDynamicTextAssetValidationResult passedResult;
	const bool bPassed = FSGDTAValidationBridge::Validate(asset, EDataValidationUsecase::Manual, passedResult);
	TestTrue(
		TEXT("The configured passing validator should have been called"),
		USGDTATestDataValidationValidator::GetValidationCallCount() > validationCallCountBeforePass);
	TestTrue(TEXT("A valid asset should pass with the passing validator"), bPassed);
	TestTrue(TEXT("The passing validator should add no issues"), passedResult.IsEmpty());

	const int32 validationCallCount = USGDTATestDataValidationValidator::GetValidationCallCount();
	USGDynamicTextAssetUnitTest* otherDta = NewObject<USGDynamicTextAssetUnitTest>();
	TestNotNull(TEXT("The other DTA fixture should be created"), otherDta);
	if (otherDta != nullptr)
	{
		FSGDynamicTextAssetValidationResult otherResult;
		FSGDTAValidationBridge::Validate(otherDta, EDataValidationUsecase::Manual, otherResult);
		TestEqual(
			TEXT("The test validator should decline another DTA class"),
			USGDTATestDataValidationValidator::GetValidationCallCount(),
			validationCallCount);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDTADataValidation_ReverseAdapter_ReportsPluginValidation,
	"Plugins.StartGames.SGDynamicTextAssets.Editor.DataValidation.ReverseAdapter.ReportsPluginValidation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDTADataValidation_ReverseAdapter_ReportsPluginValidation::RunTest(const FString&)
{
	using namespace SGDTADataValidationTestUtils;
	FScopedTestState testState;
	static_cast<void>(testState);
	USGDTATestDataValidationAsset* invalidAsset = MakeValidAsset();
	TestNotNull(TEXT("The transient invalid DTA should be created"), invalidAsset);
	if (invalidAsset == nullptr)
	{
		return false;
	}

	invalidAsset->SetUserFacingId(FString());
	TArray<FAssetData> associatedObjects;
	FDataValidationContext invalidContext(false, EDataValidationUsecase::Manual, associatedObjects);
	const EDataValidationResult invalidResult = invalidAsset->IsDataValid(invalidContext);
	TestTrue(
		TEXT("A plugin validation error should return Invalid"),
		invalidResult == EDataValidationResult::Invalid);
	TestTrue(
		TEXT("The plugin UserFacingId error should reach the engine context"),
		GetContextIssueText(invalidContext).Contains(TEXT("empty UserFacingId")));

	USGDTATestDataValidationAsset* validAsset = MakeValidAsset();
	TestNotNull(TEXT("The transient valid DTA should be created"), validAsset);
	if (validAsset == nullptr)
	{
		return false;
	}

	FDataValidationContext validContext(false, EDataValidationUsecase::Manual, associatedObjects);
	const EDataValidationResult validResult = validAsset->IsDataValid(validContext);
	TestTrue(TEXT("A valid DTA should return Valid"), validResult == EDataValidationResult::Valid);
	TestTrue(TEXT("A valid DTA should add no engine issues"), validContext.GetIssues().IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDTADataValidation_ReverseAdapter_GuardPreventsDuplicates,
	"Plugins.StartGames.SGDynamicTextAssets.Editor.DataValidation.ReverseAdapter.GuardPreventsDuplicates",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDTADataValidation_ReverseAdapter_GuardPreventsDuplicates::RunTest(const FString&)
{
	using namespace SGDTADataValidationTestUtils;
	FScopedTestState testState;
	static_cast<void>(testState);
	USGDTATestDataValidationAsset* asset = MakeValidAsset();
	TestNotNull(TEXT("The transient test DTA should be created"), asset);
	if (asset == nullptr)
	{
		return false;
	}

	asset->SetUserFacingId(FString());
	USGDTATestDataValidationAsset::ConfigureEngineResponse(
		EDataValidationResult::Invalid,
		true,
		EMessageSeverity::Error,
		INVTEXT("Independent engine validation error."));
	AddExpectedError(
		TEXT("Skipping project validators because Reason"),
		EAutomationExpectedErrorFlags::Contains,
		1);

	FSGDynamicTextAssetValidationResult result;
	const bool bPassed = FSGDTAValidationBridge::ValidateWithSubsystemForTesting(
		asset, EDataValidationUsecase::Manual, result, nullptr);
	TestFalse(TEXT("Plugin and engine errors should fail the bridge"), bPassed);
	TestEqual(
		TEXT("The plugin validation error should be reported exactly once"),
		CountEntriesContaining(result.Errors, TEXT("empty UserFacingId")),
		1);
	TestEqual(
		TEXT("The independent engine error should be reported exactly once"),
		CountEntriesContaining(result.Errors, TEXT("Independent engine validation error.")),
		1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDTADataValidation_Bridge_FallbackValidatesWithoutSubsystem,
	"Plugins.StartGames.SGDynamicTextAssets.Editor.DataValidation.Bridge.FallbackWithoutSubsystem",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDTADataValidation_Bridge_FallbackValidatesWithoutSubsystem::RunTest(const FString&)
{
	using namespace SGDTADataValidationTestUtils;
	FScopedTestState testState;
	static_cast<void>(testState);
	USGDTATestDataValidationAsset* asset = MakeValidAsset();
	TestNotNull(TEXT("The transient test DTA should be created"), asset);
	if (asset == nullptr)
	{
		return false;
	}

	USGDTATestDataValidationValidator::Configure(true, true);
	USGDTATestDataValidationAsset::ConfigureEngineResponse(
		EDataValidationResult::Invalid,
		true,
		EMessageSeverity::Error,
		INVTEXT("Fallback IsDataValid error."));
	AddExpectedError(
		TEXT("Skipping project validators because Reason"),
		EAutomationExpectedErrorFlags::Contains,
		1);

	FSGDynamicTextAssetValidationResult result;
	const bool bPassed = FSGDTAValidationBridge::ValidateWithSubsystemForTesting(
		asset, EDataValidationUsecase::Manual, result, nullptr);
	TestFalse(TEXT("The direct IsDataValid fallback should preserve its failure"), bPassed);
	TestEqual(
		TEXT("The fallback IsDataValid error should be mapped"),
		CountEntriesContaining(result.Errors, TEXT("Fallback IsDataValid error.")),
		1);
	TestEqual(
		TEXT("Project validators should not run without the subsystem"),
		USGDTATestDataValidationValidator::GetValidationCallCount(),
		0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDTADataValidation_Usecase_TriggersPassRequestedUsecase,
	"Plugins.StartGames.SGDynamicTextAssets.Editor.DataValidation.Usecase.PerTrigger",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDTADataValidation_Usecase_TriggersPassRequestedUsecase::RunTest(const FString&)
{
	using namespace SGDTADataValidationTestUtils;
	FScopedTestState testState;
	static_cast<void>(testState);
	FScopedTestDirectory testDirectory;
	USGDTATestDataValidationAsset* asset = MakeValidAsset();
	TestNotNull(TEXT("The transient test DTA should be created"), asset);
	if (asset == nullptr)
	{
		return false;
	}

	FSGDTAWritePolicy writePolicy;
	writePolicy.bRunSourceControlPreflight = false;
	FSGDTAWriteTargetState targetState;
	targetState.WritePermission = ESGDTAWritePermission::Writable;
	const FString preparedFilePath = FPaths::Combine(
		testDirectory.GetDirectory(),
		TEXT("Prepared.dta.json"));
	AddExpectedError(
		TEXT("No valid Asset Type ID found for class"),
		EAutomationExpectedErrorFlags::Contains,
		1);
	const FSGDTAPreparedWrite prepared = FSGDynamicTextAssetWritePipeline::PrepareWithTargetState(
		preparedFilePath,
		asset,
		FSGDynamicTextAssetVersion(),
		writePolicy,
		targetState,
		EDataValidationUsecase::Save);
	TestTrue(TEXT("The valid DTA should be ready to save"), prepared.IsReady());
	const TArray<EDataValidationUsecase>& usecases = TEST_ASSET_STATE.Usecases;
	if (TestEqual(TEXT("Save should validate once"), usecases.Num(), 1))
	{
		TestTrue(TEXT("The write pipeline should pass Save"), usecases[0] == EDataValidationUsecase::Save);
	}

	const FString dtaFilePath = FPaths::Combine(testDirectory.GetDirectory(), TEXT("Trigger.dta.json"));
	if (!WriteTestAssetFile(*this, dtaFilePath, TEXT("Trigger Test Asset")))
	{
		return false;
	}

	for (const EDataValidationUsecase usecase : { EDataValidationUsecase::Manual, EDataValidationUsecase::Commandlet })
	{
		const int32 usecaseCallCount = usecases.Num();
		TArray<FString> errors;
		const bool bFileValid = FSGDynamicTextAssetCookUtils::ValidateDynamicTextAssetFile(
			dtaFilePath,
			errors,
			usecase);
		TestTrue(TEXT("The trigger file should pass validation"), bFileValid);
		if (TestEqual(TEXT("The file helper should validate once"), usecases.Num(), usecaseCallCount + 1))
		{
			TestTrue(TEXT("The file helper should pass its requested usecase"), usecases.Last() == usecase);
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDTADataValidation_Changelist_PreSubmitPreservesEarlierFailure,
	"Plugins.StartGames.SGDynamicTextAssets.Editor.DataValidation.Changelist.PreSubmit",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDTADataValidation_Changelist_PreSubmitPreservesEarlierFailure::RunTest(const FString&)
{
	using namespace SGDTADataValidationTestUtils;
	FScopedTestState testState;
	static_cast<void>(testState);
	FScopedTestDirectory testDirectory;

	UEditorValidatorBase* validator = FindChangelistValidator(*this);
	if (validator == nullptr)
	{
		return false;
	}

	const FString invalidFilePath = FPaths::Combine(testDirectory.GetDirectory(), TEXT("Invalid.dta.json"));
	const FString validFilePath = FPaths::Combine(testDirectory.GetDirectory(), TEXT("Valid.dta.json"));
	const FString otherFilePath = FPaths::Combine(testDirectory.GetDirectory(), TEXT("Readme.txt"));
	TestTrue(TEXT("The invalid DTA fixture should be written"), WriteTestAssetFile(*this, invalidFilePath, FString()));
	TestTrue(TEXT("The valid DTA fixture should be written"), WriteTestAssetFile(*this, validFilePath, TEXT("Valid Test Asset")));
	TestTrue(
		TEXT("The non-DTA fixture should be written"),
		FFileHelper::SaveStringToFile(TEXT("not a DTA"), *otherFilePath));

	UDataValidationChangelist* changelist = NewObject<UDataValidationChangelist>();
	TestNotNull(TEXT("The hand-built changelist should be created"), changelist);
	if (changelist == nullptr)
	{
		return false;
	}

	const FString invalidRelativePath = MakeProjectRelativePath(invalidFilePath);
	const FString validRelativePath = MakeProjectRelativePath(validFilePath);
	const FString otherRelativePath = MakeProjectRelativePath(otherFilePath);
	const FString deletedRelativePath = MakeProjectRelativePath(
		FPaths::Combine(testDirectory.GetDirectory(), TEXT("Deleted.dta.json")));
	changelist->ModifiedFiles = { invalidRelativePath, validRelativePath, otherRelativePath };
	changelist->DeletedFiles = { deletedRelativePath };

	TArray<FAssetData> associatedObjects;
	FDataValidationContext invalidContext(
		false,
		EDataValidationUsecase::PreSubmit,
		associatedObjects);
	const FAssetData changelistAssetData(changelist);
	const EDataValidationResult invalidResult =
		validator->ValidateLoadedAsset(changelistAssetData, changelist, invalidContext);
	const FString invalidIssueText = GetContextIssueText(invalidContext);
	TestTrue(
		TEXT("An invalid modified DTA should fail the changelist"),
		invalidResult == EDataValidationResult::Invalid);
	TestTrue(TEXT("The failure should name the invalid DTA file"), invalidIssueText.Contains(invalidRelativePath));
	TestTrue(TEXT("The failure should report the empty ID"), invalidIssueText.Contains(TEXT("empty UserFacingId")));
	TestFalse(TEXT("The valid DTA should not be named as a failure"), invalidIssueText.Contains(validRelativePath));
	TestFalse(TEXT("A deleted DTA should be ignored"), invalidIssueText.Contains(deletedRelativePath));
	TestFalse(TEXT("A non-DTA file should be ignored"), invalidIssueText.Contains(otherRelativePath));
	const TArray<EDataValidationUsecase>& usecases = TEST_ASSET_STATE.Usecases;
	if (TestEqual(TEXT("Validation should continue to the second modified DTA after the failure"), usecases.Num(), 2))
	{
		TestTrue(TEXT("The invalid DTA should receive PreSubmit"), usecases[0] == EDataValidationUsecase::PreSubmit);
		TestTrue(TEXT("The valid DTA should receive PreSubmit"), usecases[1] == EDataValidationUsecase::PreSubmit);
	}

	changelist->ModifiedFiles = { validRelativePath, otherRelativePath };
	TArray<FAssetData> validAssociatedObjects;
	FDataValidationContext validContext(
		false,
		EDataValidationUsecase::PreSubmit,
		validAssociatedObjects);
	const EDataValidationResult validResult =
		validator->ValidateLoadedAsset(changelistAssetData, changelist, validContext);
	TestTrue(
		TEXT("A changelist with only valid DTA files should pass"),
		validResult == EDataValidationResult::Valid);
	TestTrue(TEXT("A valid-only changelist should add no issues"), validContext.GetIssues().IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDTADataValidation_Changelist_InternalFilesIgnored,
	"Plugins.StartGames.SGDynamicTextAssets.Editor.DataValidation.Changelist.InternalFilesIgnored",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDTADataValidation_Changelist_InternalFilesIgnored::RunTest(const FString&)
{
	using namespace SGDTADataValidationTestUtils;
	FScopedTestState testState;
	static_cast<void>(testState);
	FScopedTestDirectory testDirectory;

	UEditorValidatorBase* validator = FindChangelistValidator(*this);
	if (validator == nullptr)
	{
		return false;
	}

	// The manifest is tracked in source control, so this test only passes its path and never writes to it.
	const FString manifestFileName = TEXT("DTA_AssetBundles_Extenders.dta.json");
	const FString manifestFilePath = FPaths::ConvertRelativePathToFull(FPaths::Combine(
		FSGDynamicTextAssetFileManager::GetSerializerExtendersPath(),
		manifestFileName));
	if (!TestTrue(TEXT("The extender manifest should exist"), FPaths::FileExists(manifestFilePath)))
	{
		return false;
	}

	const FString invalidFilePath = FPaths::Combine(testDirectory.GetDirectory(), TEXT("Invalid.dta.json"));
	if (!WriteTestAssetFile(*this, invalidFilePath, FString()))
	{
		return false;
	}

	UDataValidationChangelist* changelist = NewObject<UDataValidationChangelist>();
	if (!TestNotNull(TEXT("The hand-built changelist should be created"), changelist))
	{
		return false;
	}

	const FAssetData changelistAssetData(changelist);
	const auto canValidateFiles =
		[validator, changelist, &changelistAssetData](const TArray<FString>& ModifiedFiles) -> bool
		{
			changelist->ModifiedFiles = ModifiedFiles;
			TArray<FAssetData> associatedObjects;
			FDataValidationContext context(false, EDataValidationUsecase::PreSubmit, associatedObjects);
			return validator->CanValidateAsset_Implementation(changelistAssetData, changelist, context);
		};

	const FString manifestRelativePath = MakeProjectRelativePath(manifestFilePath);
	const FString manifestIndirectPath = FPaths::Combine(TEXT("Content/.."), manifestRelativePath);
	const FString invalidRelativePath = MakeProjectRelativePath(invalidFilePath);

	TestFalse(
		TEXT("A changelist without DTA files should be declined"),
		canValidateFiles({ TEXT("Content/Readme.txt") }));
	TestFalse(
		TEXT("An internal file with a project-relative path should be declined"),
		canValidateFiles({ manifestRelativePath }));
	TestFalse(
		TEXT("An internal file with an absolute path should be declined"),
		canValidateFiles({ manifestFilePath }));
	TestFalse(
		TEXT("An internal file with a path that is not normalized should be declined"),
		canValidateFiles({ manifestIndirectPath }));
	TestTrue(
		TEXT("A changelist with an internal file and a DTA should be accepted"),
		canValidateFiles({ manifestRelativePath, invalidRelativePath }));

	// CanValidateAsset does not read the files, so this one does not have to exist.
	TestTrue(
		TEXT("A folder whose name only starts with the internal folder's name should not count as internal"),
		canValidateFiles({ TEXT("Content/_SGDynamicTextAssetsCooked/Lookalike.dta.json") }));

	changelist->ModifiedFiles = { manifestRelativePath };
	TArray<FAssetData> internalAssociatedObjects;
	FDataValidationContext internalContext(
		false,
		EDataValidationUsecase::PreSubmit,
		internalAssociatedObjects);
	const EDataValidationResult internalResult =
		validator->ValidateLoadedAsset(changelistAssetData, changelist, internalContext);
	TestTrue(
		TEXT("A changelist with only an internal file should not be validated"),
		internalResult == EDataValidationResult::NotValidated);
	TestTrue(TEXT("An internal file alone should add no issues"), internalContext.GetIssues().IsEmpty());

	changelist->ModifiedFiles = { manifestRelativePath, invalidRelativePath };
	TArray<FAssetData> mixedAssociatedObjects;
	FDataValidationContext mixedContext(
		false,
		EDataValidationUsecase::PreSubmit,
		mixedAssociatedObjects);
	const EDataValidationResult mixedResult =
		validator->ValidateLoadedAsset(changelistAssetData, changelist, mixedContext);
	const FString mixedIssueText = GetContextIssueText(mixedContext);
	TestTrue(
		TEXT("A broken DTA next to an internal file should fail the changelist"),
		mixedResult == EDataValidationResult::Invalid);
	TestEqual(TEXT("Only the broken DTA should add an issue"), mixedContext.GetIssues().Num(), 1);
	TestTrue(TEXT("The failure should name the broken DTA"), mixedIssueText.Contains(invalidRelativePath));
	TestFalse(TEXT("The failure should not name the internal file"), mixedIssueText.Contains(manifestFileName));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
