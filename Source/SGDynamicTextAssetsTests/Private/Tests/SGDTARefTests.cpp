// Copyright Start Games, Inc. All Rights Reserved.

#include "Misc/AutomationTest.h"
#include "Core/SGDynamicTextAssetRef.h"
#include "Core/SGDynamicTextAssetId.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDynamicTextAssetRef_IdLifecycle,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Core.Ref.IdLifecycle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDynamicTextAssetRef_IdLifecycle::RunTest(const FString& Parameters)
{
	FSGDynamicTextAssetRef ref;
	TestTrue(TEXT("Default-constructed ref should be null"), ref.IsNull());
	TestFalse(TEXT("Default-constructed ref should not be valid"), ref.IsValid());
	TestFalse(TEXT("Default-constructed ref ID should be invalid"), ref.GetId().IsValid());

	const FSGDynamicTextAssetId testId = FSGDynamicTextAssetId::NewGeneratedId();
	ref.SetId(testId);
	TestFalse(TEXT("After SetId, ref should not be null"), ref.IsNull());
	TestTrue(TEXT("After SetId, ref should be valid"), ref.IsValid());
	TestEqual(TEXT("GetId should return the set ID"), ref.GetId(), testId);

	FSGDynamicTextAssetRef constructed(testId);
	TestFalse(TEXT("Ref constructed with ID should not be null"), constructed.IsNull());
	TestTrue(TEXT("Ref constructed with ID should be valid before reset"), constructed.IsValid());
	TestEqual(TEXT("GetId should return the constructor ID"), constructed.GetId(), testId);
	constructed.Reset();
	TestTrue(TEXT("After Reset, ref should be null"), constructed.IsNull());
	TestFalse(TEXT("After Reset, ref should not be valid"), constructed.IsValid());
	TestFalse(TEXT("After Reset, ID should be invalid"), constructed.GetId().IsValid());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDynamicTextAssetRef_EqualityAndHash_ById,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Core.Ref.EqualityAndHash.ById",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDynamicTextAssetRef_EqualityAndHash_ById::RunTest(const FString& Parameters)
{
	FSGDynamicTextAssetId testId = FSGDynamicTextAssetId::NewGeneratedId();
	FSGDynamicTextAssetRef ref1(testId);
	FSGDynamicTextAssetRef ref2(testId);

	TestTrue(TEXT("Two refs with same ID should be equal"), ref1 == ref2);
	TestFalse(TEXT("Two refs with same ID should not be unequal"), ref1 != ref2);

	TestEqual(TEXT("Hash of refs with same ID should be equal"), GetTypeHash(ref1), GetTypeHash(ref2));

	const FSGDynamicTextAssetRef different(FSGDynamicTextAssetId::NewGeneratedId());
	TestFalse(TEXT("Two refs with different IDs should not be equal"), ref1 == different);
	TestTrue(TEXT("Two refs with different IDs should be unequal"), ref1 != different);

	const FSGDynamicTextAssetRef empty1;
	const FSGDynamicTextAssetRef empty2;
	TestTrue(TEXT("Two default refs should be equal"), empty1 == empty2);
	TestFalse(TEXT("Two default refs should not be unequal"), empty1 != empty2);

	return true;
}
